// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layout files on disk. See LayoutStore.h.

#include "pch.h"
#include "LayoutStore.h"
#include "LayoutFile.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>

#include <wil/cppwinrt.h>
#include <wil/resource.h>
#include <wil/result_macros.h>

namespace fs = std::filesystem;

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace docking
{
    namespace
    {
        constexpr wchar_t LastFileName[] = L"last-arrangement.json";

        bool WriteFailure(_In_ fs::path const& path, _In_z_ wchar_t const* operation, _In_ DWORD error)
        {
            LOG_WIN32_MSG(error == ERROR_SUCCESS ? ERROR_WRITE_FAULT : error, "%ls failed for %ls", operation, path.c_str());
            return false;
        }

        bool SameName(_In_ std::wstring const& a, _In_ std::wstring const& b)
        {
            return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        // UTF-8 bytes with an optional byte order mark. Empty bytes are empty text; bytes that
        // aren't UTF-8 are nothing.
        std::optional<std::wstring> DecodeUtf8(_In_ std::string bytes)
        {
            if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
            {
                bytes.erase(0, 3);
            }

            if (bytes.empty())
            {
                return std::wstring{};
            }

            if (bytes.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return std::nullopt;
            }

            int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);

            if (length <= 0)
            {
                return std::nullopt;
            }

            std::wstring text(static_cast<size_t>(length), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
            return text;
        }

        enum class FileRead
        {
            Read,
            Missing,
            Unreadable,
        };

        // Missing only when Windows reports that the file or a folder on its path isn't there.
        // Every other failure, including a folder with the file's name, is Unreadable.
        FileRead ReadFileBytes(_In_ fs::path const& path, _Out_ std::string& bytes, _Out_ DWORD& error)
        {
            bytes.clear();
            error = ERROR_SUCCESS;

            wil::unique_hfile file{ CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };

            if (!file)
            {
                error = GetLastError();
                return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? FileRead::Missing : FileRead::Unreadable;
            }

            if (GetFileType(file.get()) != FILE_TYPE_DISK)
            {
                error = ERROR_BAD_FILE_TYPE;
                return FileRead::Unreadable;
            }

            LARGE_INTEGER size{};

            if (!GetFileSizeEx(file.get(), &size))
            {
                error = GetLastError();
                return FileRead::Unreadable;
            }

            if (size.QuadPart > (std::numeric_limits<int>::max)())
            {
                error = ERROR_FILE_TOO_LARGE;
                return FileRead::Unreadable;
            }

            bytes.resize(static_cast<size_t>(size.QuadPart));
            size_t total = 0;

            while (total < bytes.size())
            {
                DWORD read = 0;

                if (!ReadFile(file.get(), bytes.data() + total, static_cast<DWORD>(bytes.size() - total), &read, nullptr))
                {
                    error = GetLastError();
                    bytes.clear();
                    return FileRead::Unreadable;
                }

                if (read == 0)
                {
                    break;
                }

                total += read;
            }

            bytes.resize(total);
            return FileRead::Read;
        }

        LastLayout LastLayoutResult(_In_ LastLayoutStatus status, _In_ std::wstring error)
        {
            LastLayout result;
            result.status = status;
            result.error = std::move(error);
            return result;
        }

        std::vector<LayoutEntry> Scan(_In_ fs::path const& folder, _In_ bool stock)
        {
            std::vector<LayoutEntry> out;
            std::error_code ec;

            if (folder.empty() || !fs::is_directory(folder, ec))
            {
                return out;
            }

            for (auto const& item : fs::directory_iterator(folder, ec))
            {
                if (!item.is_regular_file(ec) || item.path().extension() != L".json" || item.path().filename() == LastFileName)
                {
                    continue;
                }

                auto text = ReadUtf8File(item.path());

                if (!text)
                {
                    continue;
                }

                int order = 0;
                auto layout = FromJson(*text, nullptr, &order);

                if (!layout)
                {
                    continue;
                }

                LayoutEntry entry;
                entry.name = layout->name.empty() ? item.path().stem().wstring() : layout->name;
                entry.path = item.path();
                entry.stock = stock;
                entry.order = order;
                out.push_back(std::move(entry));
            }

            return out;
        }
    }

    _Use_decl_annotations_
    std::optional<std::wstring> ReadUtf8File(fs::path const& path)
    {
        std::ifstream file(path, std::ios::binary);

        if (!file)
        {
            return std::nullopt;
        }

        std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return DecodeUtf8(std::move(bytes));
    }

    _Use_decl_annotations_
    bool WriteUtf8File(fs::path const& path, std::wstring const& text)
    {
        try
        {
            if (text.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return WriteFailure(path, L"UTF-8 conversion", ERROR_FILE_TOO_LARGE);
            }

            std::string bytes;
            if (!text.empty())
            {
                int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
                if (length == 0)
                {
                    return WriteFailure(path, L"UTF-8 conversion", GetLastError());
                }
                bytes.resize(static_cast<size_t>(length));
                if (WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), length, nullptr, nullptr) != length)
                {
                    return WriteFailure(path, L"UTF-8 conversion", GetLastError());
                }
            }

            if (!path.parent_path().empty())
            {
                std::error_code error;
                fs::create_directories(path.parent_path(), error);
                if (error)
                {
                    return WriteFailure(path, L"Folder creation", static_cast<DWORD>(error.value()));
                }
            }

            GUID id{};
            auto result = CoCreateGuid(&id);
            if (FAILED(result))
            {
                LOG_HR_MSG(result, "Unable to name a temporary layout file");
                return false;
            }
            wchar_t name[39]{};
            if (StringFromGUID2(id, name, static_cast<int>(std::size(name))) == 0)
            {
                return WriteFailure(path, L"Temporary file name", ERROR_INVALID_DATA);
            }
            fs::path temp = path;
            temp += L".";
            temp += name;
            temp += L".tmp";

            wil::unique_hfile file{ CreateFileW(temp.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_DELETE, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr) };
            if (!file)
            {
                return WriteFailure(temp, L"Temporary file creation", GetLastError());
            }

            // Keep the handle through replacement. Failure deletes only this file, not a path
            // that another writer might now own. No cleanup is armed until CREATE_NEW succeeds.
            auto cleanup = wil::scope_exit([&]
                {
                    FILE_DISPOSITION_INFO disposition{ TRUE };
                    if (!SetFileInformationByHandle(file.get(), FileDispositionInfo, &disposition, sizeof(disposition)))
                    {
                        WriteFailure(temp, L"Temporary file cleanup", GetLastError());
                    }
                });

            size_t offset = 0;
            while (offset < bytes.size())
            {
                auto count = static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, 1 << 20));
                DWORD written = 0;
                if (!WriteFile(file.get(), bytes.data() + offset, count, &written, nullptr))
                {
                    return WriteFailure(temp, L"File write", GetLastError());
                }
                if (written == 0)
                {
                    return WriteFailure(temp, L"File write", ERROR_WRITE_FAULT);
                }
                offset += written;
            }
            if (!FlushFileBuffers(file.get()))
            {
                return WriteFailure(temp, L"File flush", GetLastError());
            }
            if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                return WriteFailure(path, L"File replacement", GetLastError());
            }

            cleanup.release();
            return true;
        }
        catch (winrt::hresult_error const&)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
        catch (std::exception const&)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    LayoutStore::LayoutStore(fs::path stockFolder, fs::path userFolder) :
        m_stock(std::move(stockFolder)), m_user(std::move(userFolder))
    {
    }

    _Use_decl_annotations_
    std::wstring LayoutStore::FileNameFor(std::wstring const& name)
    {
        std::wstring out;

        for (wchar_t c : name)
        {
            out += (c < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) ? L'-' : c;
        }

        while (!out.empty() && (out.back() == L'.' || out.back() == L' '))
        {
            out.pop_back();
        }

        if (out.empty())
        {
            out = L"Layout";
        }

        return out + L".json";
    }

    std::vector<LayoutEntry> LayoutStore::List() const
    {
        auto stock = Scan(m_stock, true);
        auto user = Scan(m_user, false);

        std::sort(stock.begin(), stock.end(), [](auto const& a, auto const& b)
            {
                return a.order != b.order ? a.order < b.order : _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
            });

        std::sort(user.begin(), user.end(), [](auto const& a, auto const& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
        stock.insert(stock.end(), std::make_move_iterator(user.begin()), std::make_move_iterator(user.end()));
        return stock;
    }

    _Use_decl_annotations_
    std::optional<LayoutEntry> LayoutStore::FindByName(std::wstring const& name) const
    {
        for (auto& entry : List())
        {
            if (SameName(entry.name, name))
            {
                return entry;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::optional<Layout> LayoutStore::Load(LayoutEntry const& entry, std::wstring* error) const
    {
        auto text = ReadUtf8File(entry.path);

        if (!text)
        {
            if (error)
            {
                *error = L"the file can't be read";
            }

            return std::nullopt;
        }

        auto layout = FromJson(*text, error);

        if (layout && layout->name.empty())
        {
            layout->name = entry.name;
        }

        return layout;
    }

    _Use_decl_annotations_
    std::optional<LayoutEntry> LayoutStore::Save(std::wstring const& name, Layout const& layout, std::wstring* error)
    {
        auto fail = [&](wchar_t const* why) -> std::optional<LayoutEntry>
        {
            if (error)
            {
                *error = why;
            }

            return std::nullopt;
        };

        if (name.empty())
        {
            return fail(L"a layout needs a name");
        }

        if (auto existing = FindByName(name); existing && existing->stock)
        {
            return fail(L"a stock layout already has that name");
        }

        Layout copy = layout;
        copy.name = name;
        copy.closedHints.clear();
        copy.lastFloating.clear();
        fs::path path = m_user / FileNameFor(name);

        if (auto existing = FindByName(name); existing && !existing->stock)
        {
            path = existing->path;
        }

        if (!WriteUtf8File(path, ToJson(copy)))
        {
            return fail(L"the file can't be written");
        }

        return LayoutEntry{ name, path, false, 0 };
    }

    _Use_decl_annotations_
    bool LayoutStore::Delete(LayoutEntry const& entry)
    {
        std::error_code ec;
        return !entry.stock && fs::remove(entry.path, ec);
    }

    _Use_decl_annotations_
    std::optional<LayoutEntry> LayoutStore::Rename(LayoutEntry const& entry, std::wstring const& newName, std::wstring* error)
    {
        if (entry.stock)
        {
            if (error)
            {
                *error = L"stock layouts can't be renamed";
            }

            return std::nullopt;
        }

        auto layout = Load(entry, error);

        if (!layout)
        {
            return std::nullopt;
        }

        if (auto other = FindByName(newName); other && other->path != entry.path)
        {
            if (error)
            {
                *error = L"another layout already has that name";
            }

            return std::nullopt;
        }

        auto saved = Save(newName, *layout, error);

        if (saved && saved->path != entry.path)
        {
            std::error_code ec;
            fs::remove(entry.path, ec);
        }

        return saved;
    }

    std::optional<Layout> LayoutStore::LoadLast() const
    {
        auto text = ReadUtf8File(m_user / LastFileName);
        return text ? FromJson(*text) : std::nullopt;
    }

    LastLayout LayoutStore::ReadLast() const
    {
        std::string bytes;
        DWORD error = ERROR_SUCCESS;

        switch (ReadFileBytes(m_user / LastFileName, bytes, error))
        {
        case FileRead::Missing:
            return LastLayoutResult(LastLayoutStatus::Missing, {});
        case FileRead::Unreadable:
            return LastLayoutResult(LastLayoutStatus::Unreadable, L"the file couldn't be read (Windows error " + std::to_wstring(error) + L")");
        case FileRead::Read:
            break;
        }

        // The bytes were read, so text that isn't UTF-8 is a problem with the file's content.
        auto text = DecodeUtf8(std::move(bytes));

        if (!text)
        {
            return LastLayoutResult(LastLayoutStatus::Invalid, L"the file isn't UTF-8 text");
        }

        if (text->empty())
        {
            return LastLayoutResult(LastLayoutStatus::Invalid, L"the file is empty");
        }

        try
        {
            JsonObject o{ nullptr };

            if (!JsonObject::TryParse(winrt::hstring(*text), o))
            {
                return LastLayoutResult(LastLayoutStatus::Invalid, L"the file isn't JSON");
            }

            if (!o.HasKey(L"format") || o.GetNamedValue(L"format").ValueType() != JsonValueType::Number)
            {
                return LastLayoutResult(LastLayoutStatus::Invalid, L"the file has no layout format number");
            }

            // FromJson reads the format as a whole number, so anything from the next whole
            // number up is newer.
            double const format = o.GetNamedNumber(L"format");

            if (format >= LayoutFormat + 1.0)
            {
                return LastLayoutResult(LastLayoutStatus::Unsupported, L"the file is a newer layout format than this version reads");
            }

            if (format < 1.0)
            {
                return LastLayoutResult(LastLayoutStatus::Invalid, L"the file's layout format number isn't valid");
            }

            std::wstring why;
            auto layout = FromJson(*text, &why);

            if (!layout)
            {
                return LastLayoutResult(LastLayoutStatus::Invalid, std::move(why));
            }

            LastLayout result;
            result.status = LastLayoutStatus::Loaded;
            result.layout = std::move(layout);
            return result;
        }
        catch (winrt::hresult_error const& e)
        {
            // A value of the wrong JSON type.
            return LastLayoutResult(LastLayoutStatus::Invalid, std::wstring{ e.message() });
        }
    }

    _Use_decl_annotations_
    bool LayoutStore::SaveLast(Layout const& layout)
    {
        return WriteUtf8File(m_user / LastFileName, ToJson(layout));
    }
}
