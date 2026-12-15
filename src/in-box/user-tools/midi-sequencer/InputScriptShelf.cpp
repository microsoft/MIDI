// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "InputScriptShelf.h"
#include "MidiAppFileIo.h"
#include "MidiScriptTypes.h"

#include <algorithm>
#include <system_error>

namespace midisequencer
{
    _Use_decl_annotations_
    bool IsInputScriptName(std::wstring_view name) noexcept
    {
        if (name.size() <= 3 || name.size() > 255 || _wcsnicmp(name.data() + name.size() - 3, L".js", 3) != 0 ||
            name.find_first_of(L"<>:\"/\\|?*") != name.npos ||
            std::ranges::any_of(name, [](wchar_t ch) { return ch < 32; })) { return false; }

        // Windows also treats a reserved name followed by an extension as a device.
        auto stem = name.substr(0, name.find(L'.'));
        while (!stem.empty() && stem.back() == L' ') { stem.remove_suffix(1); }
        for (std::wstring_view reserved : { L"CON", L"NUL", L"AUX", L"PRN", L"CONIN$", L"CONOUT$" })
        {
            if (stem.size() == reserved.size() && !_wcsnicmp(stem.data(), reserved.data(), stem.size())) { return false; }
        }
        if (stem.size() == 4 && (!_wcsnicmp(stem.data(), L"COM", 3) || !_wcsnicmp(stem.data(), L"LPT", 3)))
        {
            auto ch = stem[3];
            if ((ch >= L'0' && ch <= L'9') || ch == 0xB9 || ch == 0xB2 || ch == 0xB3) { return false; }
        }
        return true;
    }

    _Use_decl_annotations_
    std::vector<std::wstring> ListInputScripts(std::filesystem::path const& folder)
    {
        std::filesystem::create_directories(folder);
        std::vector<std::wstring> names;
        for (auto const& entry : std::filesystem::directory_iterator(folder))
        {
            auto name = entry.path().filename().wstring();
            if (IsInputScriptName(name) && std::filesystem::is_regular_file(entry.symlink_status()) &&
                entry.file_size() <= midiscript::Limits{}.ScriptBytes)
            {
                names.emplace_back(std::move(name));
            }
        }
        std::ranges::sort(names);
        return names;
    }

    _Use_decl_annotations_
    MidiScriptSource ReadInputScript(std::filesystem::path const& folder, std::wstring const& name)
    {
        if (!IsInputScriptName(name)) { throw std::invalid_argument("Invalid input script name"); }
        // Inspect the opened file, not a path that could have changed since the picker listed it.
        midiapp::details::FileHandle file{ ::CreateFileW((folder / name).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr) };
        if (!file.IsValid()) { throw std::system_error(::GetLastError(), std::system_category()); }
        FILE_ATTRIBUTE_TAG_INFO info{};
        if (!::GetFileInformationByHandleEx(file.Get(), FileAttributeTagInfo, &info, sizeof(info)))
        {
            throw std::system_error(::GetLastError(), std::system_category());
        }
        if ((info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || IsReparseTagNameSurrogate(info.ReparseTag) ||
            ::GetFileType(file.Get()) != FILE_TYPE_DISK)
        {
            throw std::system_error(ERROR_INVALID_DATA, std::system_category());
        }
        LARGE_INTEGER size{};
        if (!::GetFileSizeEx(file.Get(), &size)) { throw std::system_error(::GetLastError(), std::system_category()); }
        if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > midiscript::Limits{}.ScriptBytes)
        {
            throw std::system_error(ERROR_FILE_TOO_LARGE, std::system_category());
        }
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read{};
        if (!::ReadFile(file.Get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr))
        {
            throw std::system_error(::GetLastError(), std::system_category());
        }
        if (read != bytes.size()) { throw std::system_error(ERROR_READ_FAULT, std::system_category()); }
        auto source = MidiScriptSource::Read(std::move(bytes));
        if (!source) { throw std::system_error(ERROR_NO_UNICODE_TRANSLATION, std::system_category()); }
        return std::move(*source);
    }
}
