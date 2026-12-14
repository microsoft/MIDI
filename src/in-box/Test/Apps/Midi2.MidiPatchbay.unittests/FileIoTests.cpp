// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "FileIoTests.h"

#include "MidiAppFileIo.h"
#include "MidiAppUtf8.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    // A folder of the test's own in %TEMP%. It's always new, so removing it can't touch anything else.
    class ScratchFolder
    {
    public:
        ScratchFolder()
        {
            static int s_count{ 0 };

            wchar_t temp[MAX_PATH + 1]{};

            if (::GetTempPathW(MAX_PATH + 1, temp) == 0)
            {
                return;
            }

            m_root = std::filesystem::path{ temp } / (L"MidiAppFileIoTest-" +
                std::to_wstring(::GetCurrentProcessId()) + L"-" +
                std::to_wstring(::GetTickCount64()) + L"-" +
                std::to_wstring(++s_count));

            m_created = ::CreateDirectoryW(m_root.c_str(), nullptr) != FALSE;
        }

        ~ScratchFolder()
        {
            if (m_created)
            {
                std::error_code ec{};
                std::filesystem::remove_all(m_root, ec);
            }
        }

        ScratchFolder(ScratchFolder const&) = delete;
        ScratchFolder& operator=(ScratchFolder const&) = delete;

        bool Created() const noexcept { return m_created; }

        std::wstring Path(_In_ std::wstring const& name) const { return (m_root / name).wstring(); }

        size_t FileCount() const
        {
            std::error_code ec{};
            size_t count{ 0 };

            for (auto const& entry : std::filesystem::directory_iterator{ m_root, ec })
            {
                (void)entry;
                count++;
            }

            return count;
        }

    private:
        std::filesystem::path m_root{};
        bool m_created{ false };
    };

    std::string AsText(_In_ std::vector<uint8_t> const& bytes)
    {
        return std::string{ reinterpret_cast<char const*>(bytes.data()), bytes.size() };
    }

    // "Unicode" with accented vowels, a music note and an emoji, spelled out as escapes so the test
    // doesn't depend on how the source file is saved
    constexpr wchar_t NonAsciiWide[] = L"\u00DCn\u00EFc\u00F6d\u00E9 \u266A \U0001F3B9";
    constexpr char NonAsciiUtf8[] =
        "\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB6" "d" "\xC3\xA9" " " "\xE2\x99\xAA" " " "\xF0\x9F\x8E\xB9";
}

void FileIoTests::AFileOverTheLimitIsRefused()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    auto const path = folder.Path(L"ten.bin");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(path, std::string_view{ "0123456789" }).Succeeded());

    auto const refused = midiapp::ReadFileBytes(path, 9);
    VERIFY_ARE_EQUAL(static_cast<DWORD>(ERROR_FILE_TOO_LARGE), refused.Error);
    VERIFY_IS_TRUE(refused.Bytes.empty());

    auto const allowed = midiapp::ReadFileBytes(path, 10);
    VERIFY_IS_TRUE(allowed.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 10 }, allowed.Bytes.size());
}

void FileIoTests::AMissingFileReportsItsError()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    auto const missing = midiapp::ReadFileBytes(folder.Path(L"not-there.json"), midiapp::NoFileSizeLimit);

    VERIFY_IS_FALSE(missing.Succeeded());
    VERIFY_ARE_EQUAL(static_cast<DWORD>(ERROR_FILE_NOT_FOUND), missing.Error);
    VERIFY_IS_TRUE(missing.Bytes.empty());
}

void FileIoTests::WrittenBytesReadBackTheSame()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    std::vector<uint8_t> bytes{};

    for (uint32_t i = 0; i < 1000; i++)
    {
        bytes.push_back(static_cast<uint8_t>(i * 7));
    }

    auto const path = folder.Path(L"bytes.bin");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(path, bytes).Succeeded());

    auto const read = midiapp::ReadFileBytes(path, bytes.size());
    VERIFY_IS_TRUE(read.Succeeded());
    VERIFY_IS_TRUE(read.Bytes == bytes);

    // an empty file is a file, not a failure
    auto const emptyPath = folder.Path(L"empty.bin");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(emptyPath, std::string_view{}).Succeeded());

    auto const empty = midiapp::ReadFileBytes(emptyPath, 0);
    VERIFY_IS_TRUE(empty.Succeeded());
    VERIFY_IS_TRUE(empty.Bytes.empty());
}

void FileIoTests::ReplacingAFileLeavesNoTemporaryFile()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    auto const path = folder.Path(L"patch.json");

    VERIFY_IS_TRUE(midiapp::WriteFileBytes(path, std::string_view{ "a longer first version" }).Succeeded());
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(path, std::string_view{ "second" }).Succeeded());

    VERIFY_IS_TRUE(AsText(midiapp::ReadFileBytes(path, 1024).Bytes) == "second");
    VERIFY_ARE_EQUAL(static_cast<DWORD>(INVALID_FILE_ATTRIBUTES),
        ::GetFileAttributesW((path + midiapp::TemporaryWriteSuffix).c_str()));
    VERIFY_ARE_EQUAL(size_t{ 1 }, folder.FileCount());

    // a write that can't be moved into place, because the target is a folder, cleans up after itself
    auto const blocked = folder.Path(L"blocked");
    VERIFY_IS_TRUE(::CreateDirectoryW(blocked.c_str(), nullptr) != FALSE);
    VERIFY_IS_FALSE(midiapp::WriteFileBytes(blocked, std::string_view{ "data" }).Succeeded());
    VERIFY_ARE_EQUAL(static_cast<DWORD>(INVALID_FILE_ATTRIBUTES),
        ::GetFileAttributesW((blocked + midiapp::TemporaryWriteSuffix).c_str()));
}

void FileIoTests::Utf8RoundTripsNonAsciiText()
{
    auto const utf8 = midiapp::WideToUtf8(NonAsciiWide);
    VERIFY_IS_TRUE(utf8 == NonAsciiUtf8);

    VERIFY_IS_TRUE(midiapp::Utf8ToWide(utf8) == NonAsciiWide);

    std::wstring strict{};
    VERIFY_IS_TRUE(midiapp::TryUtf8ToWide(utf8, strict));
    VERIFY_IS_TRUE(strict == NonAsciiWide);

    // a byte order mark is dropped only when asked
    std::string const marked = std::string{ "\xEF\xBB\xBF" } + utf8;
    VERIFY_IS_TRUE(midiapp::Utf8ToWide(midiapp::WithoutUtf8ByteOrderMark(marked)) == NonAsciiWide);
    VERIFY_IS_TRUE(midiapp::Utf8ToWide(marked) == std::wstring{ L"\uFEFF" } + NonAsciiWide);
}

void FileIoTests::EmptyTextConvertsToEmptyText()
{
    VERIFY_IS_TRUE(midiapp::Utf8ToWide(std::string_view{}).empty());
    VERIFY_IS_TRUE(midiapp::WideToUtf8(std::wstring_view{}).empty());
    VERIFY_IS_TRUE(midiapp::WithoutUtf8ByteOrderMark(std::string_view{}).empty());

    std::wstring strict{ L"left over" };
    VERIFY_IS_TRUE(midiapp::TryUtf8ToWide(std::string_view{}, strict));
    VERIFY_IS_TRUE(strict.empty());
}

void FileIoTests::InvalidUtf8IsReplacedOrRefused()
{
    std::string_view const invalid{ "A\xFF" "B" };

    VERIFY_IS_TRUE(midiapp::Utf8ToWide(invalid) == L"A\uFFFDB");

    std::wstring strict{ L"left over" };
    VERIFY_IS_FALSE(midiapp::TryUtf8ToWide(invalid, strict));
    VERIFY_IS_TRUE(strict.empty());

    // an unpaired surrogate can't be written as UTF-8, so it becomes the replacement character
    VERIFY_IS_TRUE(midiapp::WideToUtf8(std::wstring_view{ L"x\xD800y" }) == "x" "\xEF\xBF\xBD" "y");
}

void FileIoTests::BytesAreAZipOnlyWhenTheyStartWithTheSignature()
{
    auto const isZip = [](std::vector<uint8_t> const& bytes)
        {
            return midiapp::StartsWithZipSignature(bytes);
        };

    // "PK", 3, 4, and then whatever the zip holds
    VERIFY_IS_TRUE(isZip({ 0x50, 0x4B, 0x03, 0x04 }));
    VERIFY_IS_TRUE(isZip({ 0x50, 0x4B, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08 }));

    // a patch is JSON text, with or without the byte order mark an editor can add
    VERIFY_IS_FALSE(isZip({ '{' }));
    VERIFY_IS_FALSE(isZip({ 0xEF, 0xBB, 0xBF, '{' }));

    VERIFY_IS_FALSE(isZip({}));
    VERIFY_IS_FALSE(isZip({ 0x50, 0x4B, 0x03 }));

    // "PK", 5, 6 is all there is in a zip with nothing in it
    VERIFY_IS_FALSE(isZip({ 0x50, 0x4B, 0x05, 0x06 }));
}

void FileIoTests::AFileIsAZipByItsFirstBytesWhateverItsSize()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    // One byte over the 4 MB a patch file can be, so ReadFileBytes refuses it and returns no bytes
    // at all. The signature is still found, because only the first four bytes are read.
    constexpr size_t PatchFileLimit{ 4 * 1024 * 1024 };

    std::vector<uint8_t> big(PatchFileLimit + 1, 0x20);
    std::copy(std::begin(midiapp::ZipFileSignature), std::end(midiapp::ZipFileSignature), big.begin());

    auto const bigPath = folder.Path(L"big.midipatch");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(bigPath, big).Succeeded());

    VERIFY_ARE_EQUAL(static_cast<DWORD>(ERROR_FILE_TOO_LARGE), midiapp::ReadFileBytes(bigPath, PatchFileLimit).Error);
    VERIFY_IS_TRUE(midiapp::FileStartsWithZipSignature(bigPath));
    VERIFY_IS_TRUE(midiapp::FileStartsWithZipSignature(bigPath.c_str()));

    VERIFY_IS_FALSE(midiapp::FileStartsWithZipSignature(folder.Path(L"not-there.midipatch")));

    auto const emptyPath = folder.Path(L"empty.midipatch");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(emptyPath, std::string_view{}).Succeeded());
    VERIFY_IS_FALSE(midiapp::FileStartsWithZipSignature(emptyPath));

    auto const jsonPath = folder.Path(L"plain.midipatch");
    VERIFY_IS_TRUE(midiapp::WriteFileBytes(jsonPath, std::string_view{ "{\"name\":\"A patch\"}" }).Succeeded());
    VERIFY_IS_FALSE(midiapp::FileStartsWithZipSignature(jsonPath));
}
