// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Strings looked up by key. See Strings.h.

#include "pch.h"
#include "Strings.h"

#include <fstream>
#include <iterator>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace commandkit::strings
{
    namespace
    {
        using Table = std::unordered_map<std::wstring, std::wstring>;

        struct Current
        {
            std::shared_mutex lock;
            std::shared_ptr<Lookup const> installed;
            std::shared_ptr<Lookup const> fallback;
        };

        Current& State() noexcept
        {
            static Current state;
            return state;
        }

        // A map name becomes a file name, so it can't reach outside the folder.
        bool IsPlainName(_In_ std::wstring_view name) noexcept
        {
            return !name.empty() && name.find_first_of(L"\\/:*?\"<>|") == std::wstring_view::npos && name != L"." && name != L"..";
        }

        Table ReadResw(_In_ std::filesystem::path const& file)
        {
            Table table;

            try
            {
                std::ifstream in(file, std::ios::binary);

                if (!in)
                {
                    return table;
                }

                std::string bytes{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
                std::string_view text = bytes;

                if (text.starts_with("\xEF\xBB\xBF"))
                {
                    text.remove_prefix(3);
                }

                winrt::Windows::Data::Xml::Dom::XmlDocument document;
                document.LoadXml(winrt::to_hstring(text));

                for (auto const& node : document.SelectNodes(L"/root/data"))
                {
                    auto element = node.try_as<winrt::Windows::Data::Xml::Dom::XmlElement>();
                    auto value = element ? element.SelectSingleNode(L"value") : nullptr;

                    if (!element || !value)
                    {
                        continue;
                    }

                    auto name = element.GetAttribute(L"name");

                    if (!name.empty())
                    {
                        table.insert_or_assign(std::wstring{ name }, std::wstring{ value.InnerText() });
                    }
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION_MSG("Couldn't read the strings in %ls", file.c_str());
            }

            return table;
        }

        std::vector<std::wstring> PreferredLanguages()
        {
            std::vector<std::wstring> languages;
            ULONG count = 0;
            ULONG size = 0;

            if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0)
            {
                std::wstring buffer(size, L'\0');

                if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size))
                {
                    for (auto at = buffer.c_str(); *at != L'\0'; at += wcslen(at) + 1)
                    {
                        languages.emplace_back(at);
                    }
                }
            }

            languages.emplace_back(L"en-US");
            return languages;
        }

        std::filesystem::path ModulePath()
        {
            HMODULE module = nullptr;

            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&ModulePath), &module))
            {
                return {};
            }

            std::wstring path(MAX_PATH, L'\0');

            for (;;)
            {
                auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));

                if (length == 0)
                {
                    return {};
                }

                if (length < path.size())
                {
                    path.resize(length);
                    return path;
                }

                path.resize(path.size() * 2);
            }
        }

        std::shared_ptr<Lookup const> CurrentLookup()
        {
            auto& state = State();

            {
                std::shared_lock hold(state.lock);

                if (state.installed)
                {
                    return state.installed;
                }

                if (state.fallback)
                {
                    return state.fallback;
                }
            }

            auto folder = DefaultReswFolder();
            auto made = std::make_shared<Lookup const>(folder.empty() ? Lookup{} : ReswFolderLookup(std::move(folder)));

            std::unique_lock hold(state.lock);

            if (state.installed)
            {
                return state.installed;
            }

            if (!state.fallback)
            {
                state.fallback = std::move(made);
            }

            return state.fallback;
        }
    }

    _Use_decl_annotations_
    void SetLookup(Lookup lookup) noexcept
    {
        try
        {
            auto made = lookup ? std::make_shared<Lookup const>(std::move(lookup)) : nullptr;
            auto& state = State();
            std::unique_lock hold(state.lock);
            state.installed = std::move(made);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    Lookup ReswFolderLookup(std::filesystem::path folder)
    {
        struct Folder
        {
            std::filesystem::path path;
            std::mutex lock;
            std::unordered_map<std::wstring, std::shared_ptr<Table const>> maps;
        };

        auto shared = std::make_shared<Folder>();
        shared->path = std::move(folder);

        return [shared](std::wstring_view map, std::wstring_view key) -> std::optional<std::wstring>
        {
            if (!IsPlainName(map))
            {
                return std::nullopt;
            }

            std::shared_ptr<Table const> table;

            {
                std::scoped_lock hold(shared->lock);
                auto found = shared->maps.find(std::wstring{ map });

                if (found == shared->maps.end())
                {
                    auto file = shared->path / (std::wstring{ map } + L".resw");
                    found = shared->maps.emplace(std::wstring{ map }, std::make_shared<Table const>(ReadResw(file))).first;
                }

                table = found->second;
            }

            auto text = table->find(std::wstring{ key });

            if (text == table->end())
            {
                return std::nullopt;
            }

            return text->second;
        };
    }

    std::filesystem::path DefaultReswFolder() noexcept
    {
        try
        {
            auto module = ModulePath();

            if (module.empty())
            {
                return {};
            }

            auto strings = module.parent_path() / L"Strings";

            for (auto const& language : PreferredLanguages())
            {
                std::error_code error;
                auto folder = strings / language;

                if (std::filesystem::is_directory(folder, error))
                {
                    return folder;
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return {};
    }

    _Use_decl_annotations_
    std::wstring Get(std::wstring_view map, std::wstring_view key) noexcept
    {
        try
        {
            auto lookup = CurrentLookup();

            if (lookup && *lookup)
            {
                if (auto text = (*lookup)(map, key))
                {
                    return std::move(*text);
                }
            }

            return std::wstring{ key };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        try
        {
            return std::wstring{ key };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring Fill(std::wstring_view text, std::initializer_list<std::wstring_view> args) noexcept
    {
        try
        {
            std::wstring out;
            out.reserve(text.size());

            for (size_t at = 0; at < text.size(); ++at)
            {
                auto c = text[at];

                if ((c == L'{' || c == L'}') && at + 1 < text.size() && text[at + 1] == c)
                {
                    out += c;
                    ++at;
                    continue;
                }

                if (c == L'{' && at + 2 < text.size() && text[at + 2] == L'}' && text[at + 1] >= L'0' && text[at + 1] <= L'9')
                {
                    auto index = static_cast<size_t>(text[at + 1] - L'0');

                    if (index < args.size())
                    {
                        out += *(args.begin() + index);
                        at += 2;
                        continue;
                    }
                }

                out += c;
            }

            return out;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        try
        {
            return std::wstring{ text };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring Format(std::wstring_view map, std::wstring_view key, std::initializer_list<std::wstring_view> args) noexcept
    {
        return Fill(Get(map, key), args);
    }

    _Use_decl_annotations_
    std::wstring FormatCount(std::wstring_view map, std::wstring_view oneKey, std::wstring_view manyKey, uint64_t count) noexcept
    {
        if (count == 1)
        {
            return Get(map, oneKey);
        }

        std::wstring number;

        try
        {
            number = std::to_wstring(count);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return Format(map, manyKey, { number });
    }
}
