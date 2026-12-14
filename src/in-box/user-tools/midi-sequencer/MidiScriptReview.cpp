// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "MidiScriptReview.h"
#include "MidiAppFileIo.h"
#include "MidiAppUtf8.h"
#include "MidiScriptTypes.h"

#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <system_error>

#pragma comment(lib, "bcrypt.lib")

namespace midisequencer
{
    namespace
    {
        constexpr std::string_view Header = "MIDI Sequencer script approvals 1\n";
        constexpr size_t HashLength = 64;
        constexpr size_t MaxApprovals = 4096;

        bool IsHidden(_In_ wchar_t ch) noexcept
        {
            return ch == 0x061C || ch == 0x200E || ch == 0x200F || (ch >= 0x202A && ch <= 0x202E) ||
                (ch >= 0x2066 && ch <= 0x2069) || ch == 0x00AD || (ch >= 0x200B && ch <= 0x200D) ||
                ch == 0x2060 || ch == 0xFEFF || (ch < 32 && ch != L'\t' && ch != L'\r' && ch != L'\n');
        }

        std::set<std::string> ReadApprovals(_In_ std::filesystem::path const& path)
        {
            auto const file = midiapp::ReadFileBytes(path.c_str(), Header.size() + MaxApprovals * (HashLength + 1));
            if (file.Error == ERROR_FILE_NOT_FOUND || file.Error == ERROR_PATH_NOT_FOUND || file.Error == ERROR_FILE_TOO_LARGE || (file.Bytes.empty() && file.Succeeded())) { return {}; }
            if (!file.Succeeded()) { throw std::system_error(file.Error, std::system_category()); }
            std::string_view lines{ reinterpret_cast<char const*>(file.Bytes.data()), file.Bytes.size() };
            if (!lines.starts_with(Header)) { return {}; }
            lines.remove_prefix(Header.size());
            std::set<std::string> hashes;
            while (!lines.empty())
            {
                if (lines.size() < HashLength + 1 || lines[HashLength] != '\n') { return {}; }
                auto const hash = lines.substr(0, HashLength);
                if (hash.find_first_not_of("0123456789abcdef") != hash.npos) { return {}; }
                hashes.emplace(hash);
                lines.remove_prefix(HashLength + 1);
            }
            return hashes;
        }

        // Two windows may review different files. In particular, a save must not undo Forget all.
        midiapp::details::FileHandle LockForWrite(_In_ std::filesystem::path const& path)
        {
            std::filesystem::create_directories(path.parent_path());
            auto const lock = ::CreateFileW((path.wstring() + L".lock").c_str(), GENERIC_WRITE | DELETE, 0,
                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            if (lock == INVALID_HANDLE_VALUE) { throw std::system_error(::GetLastError(), std::system_category()); }
            return midiapp::details::FileHandle{ lock };
        }
    }

    _Use_decl_annotations_
    std::optional<MidiScriptSource> MidiScriptSource::Read(std::string bytes)
    {
        if (bytes.size() > midiscript::Limits{}.ScriptBytes) { return {}; }
        std::wstring text;
        if (!midiapp::TryUtf8ToWide(midiapp::WithoutUtf8ByteOrderMark(bytes), text)) { return {}; }
        MidiScriptSource source;
        std::array<UCHAR, 32> digest{};
        auto const status = ::BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
            reinterpret_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), digest.data(), static_cast<ULONG>(digest.size()));
        if (!BCRYPT_SUCCESS(status)) { throw std::system_error(ERROR_GEN_FAILURE, std::system_category(), "BCryptHash"); }
        for (auto byte : digest) { source.m_hash += std::format("{:02x}", byte); }
        source.m_hidden = ContainsHidden(text);
        source.m_reviewText = source.m_hidden ? WithVisibleMarkers(text) : std::move(text);
        source.m_bytes = std::move(bytes);
        return source;
    }

    _Use_decl_annotations_
    bool MidiScriptSource::ContainsHidden(std::wstring_view text) noexcept
    {
        return std::ranges::any_of(text, IsHidden);
    }

    _Use_decl_annotations_
    std::wstring MidiScriptSource::WithVisibleMarkers(std::wstring_view text)
    {
        std::wstring visible;
        for (auto ch : text)
        {
            if (IsHidden(ch))
            {
                visible += std::format(L"<U+{:04X}>", static_cast<unsigned>(ch));
            }
            else { visible.push_back(ch); }
        }
        return visible;
    }

    _Use_decl_annotations_
    bool MidiScriptApprovals::Allows(MidiScriptSource const& source) const
    {
        return ApprovedHashes().contains(source.Hash());
    }

    std::set<std::string> MidiScriptApprovals::ApprovedHashes() const { return ReadApprovals(m_file); }

    _Use_decl_annotations_
    void MidiScriptApprovals::Approve(MidiScriptSource const& source) const
    {
        auto lock = LockForWrite(m_file);
        auto hashes = ReadApprovals(m_file);
        if (!hashes.insert(source.Hash()).second) { return; }
        if (hashes.size() > MaxApprovals) { throw std::system_error(ERROR_TOO_MANY_NAMES, std::system_category()); }
        std::string bytes{ Header };
        for (auto const& hash : hashes) { bytes += hash; bytes += '\n'; }
        auto const written = midiapp::WriteFileBytes(m_file.c_str(), std::string_view{ bytes });
        if (!written.Succeeded()) { throw std::system_error(written.Error, std::system_category()); }
    }

    void MidiScriptApprovals::ForgetAll() const
    {
        auto lock = LockForWrite(m_file);
        std::filesystem::remove(m_file);
    }
}
