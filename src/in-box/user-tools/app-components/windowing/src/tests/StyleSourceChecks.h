// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Checks on a library's styles, read from its source: each App key a style reads with
// {ThemeResource} must be one the appearance dictionary defines, and a library that also loads
// without the docking library must install a fallback for each key it reads. DockingTests runs them
// on this folder's libraries. A repository can run them on its own libraries too, by adding test
// sources to DockingTests with the DockingTestsExtraSources property.

#pragma once

#include "Appearance.h"
#include "AppearanceXaml.h"
#include "LayoutStore.h"

#include <filesystem>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace docking::tests
{
    inline std::set<std::wstring> Matches(
        _In_ std::wstring const& text,
        _In_ std::wregex const& pattern)
    {
        std::set<std::wstring> out;

        for (std::wsregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it)
        {
            out.insert((*it)[1].str());
        }

        return out;
    }

    inline std::set<std::wstring> DefinedKeys(_In_ std::wstring const& xaml)
    {
        return Matches(xaml, std::wregex(LR"re(x:Key="([^"]+)")re"));
    }

    inline std::set<std::wstring> ReferencedKeys(_In_ std::wstring const& text)
    {
        return Matches(text, std::wregex(LR"re(\{(?:ThemeResource|StaticResource)\s+([A-Za-z0-9_.]+)\s*\})re"));
    }

    inline std::set<std::wstring> AppKeys(_In_ std::wstring const& text)
    {
        std::set<std::wstring> out;

        for (auto const& key : ReferencedKeys(text))
        {
            if (key.starts_with(L"App"))
            {
                out.insert(key);
            }
        }

        return out;
    }

    // The folder that holds model\, view\, and tests\.
    inline std::filesystem::path WindowingSourceRoot()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path();
    }

    inline std::wstring ReadSource(
        _In_ std::filesystem::path const& root,
        _In_ std::filesystem::path const& relative)
    {
        // A source that is missing or isn't UTF-8 reads as empty, so the checks on it fail.
        return ReadUtf8File(root / relative).value_or(std::wstring{});
    }

    // AppearanceKeys.h: constant name to key, for code written as docking::keys::Name.
    inline std::map<std::wstring, std::wstring> AppearanceKeyNames()
    {
        std::map<std::wstring, std::wstring> names;
        auto header = ReadSource(WindowingSourceRoot(), L"model\\AppearanceKeys.h");
        std::wregex constant(LR"re(wchar_t (\w+)\[\] = L"(\w+)")re");

        for (std::wsregex_iterator it(header.begin(), header.end(), constant), end; it != end; ++it)
        {
            names[(*it)[1].str()] = (*it)[2].str();
        }

        return names;
    }

    // Each App key the styles in these files read must be one the app's dictionary defines.
    inline void CheckStylesUseDefinedKeys(
        _In_ std::filesystem::path const& root,
        _In_ std::vector<std::wstring> const& files)
    {
        auto defined = DefinedKeys(AppearanceResourcesXaml(Appearance{}));

        for (auto const& file : files)
        {
            auto text = ReadSource(root, file);
            VERIFY_IS_FALSE(text.empty(), file.c_str());
            VERIFY_IS_FALSE(AppKeys(text).empty(), file.c_str());

            for (auto const& key : AppKeys(text))
            {
                VERIFY_IS_TRUE(defined.contains(key), (file + L" uses " + key).c_str());
            }
        }
    }

    struct StyleLibrary
    {
        std::vector<std::wstring> styles;  // files whose XAML reads App keys
        std::wstring fallbacks;            // the file that installs the fallbacks
        std::wstring code;                 // a folder whose code reads keys by name (LookNumber), or empty
        std::wstring names;                // the library's own copy of the key names, or empty (it uses AppearanceKeys.h)
        size_t minimumCodeFiles = 1;       // how many .cpp files the code folder has at least, so a wrong path fails
    };

    // A library that also loads without the docking library: each App key its styles and code read
    // must have a fallback it installs first.
    inline void CheckStylesHaveFallbacks(
        _In_ std::filesystem::path const& root,
        _In_ StyleLibrary const& library)
    {
        auto names = AppearanceKeyNames();
        VERIFY_IS_TRUE(names.size() > 30);
        std::wregex constant(LR"re(wchar_t (\w+)\[\] = L"(\w+)")re");

        // A library that spells the names itself (one that doesn't include the docking headers) must
        // spell each the same as AppearanceKeys.h.
        if (!library.names.empty())
        {
            auto own = ReadSource(root, library.names);
            size_t count = 0;

            for (std::wsregex_iterator it(own.begin(), own.end(), constant), end; it != end; ++it, ++count)
            {
                auto name = (*it)[1].str();
                VERIFY_IS_TRUE(names.contains(name), (library.names + L" has " + name + L", which AppearanceKeys.h doesn't").c_str());
                VERIFY_ARE_EQUAL(names[name], (*it)[2].str(), (library.names + L": " + name).c_str());
            }

            VERIFY_IS_TRUE(count > 0, library.names.c_str());
        }

        auto fallbackText = ReadSource(root, library.fallbacks);
        std::set<std::wstring> fallbacks = Matches(fallbackText, std::wregex(LR"re(put\(L"(App\w+)")re"));

        for (auto const& name : Matches(fallbackText, std::wregex(LR"re(put\((?:docking::)?keys::(\w+))re")))
        {
            fallbacks.insert(names[name]);
        }

        VERIFY_IS_FALSE(fallbacks.empty(), library.fallbacks.c_str());

        for (auto const& styles : library.styles)
        {
            for (auto const& key : AppKeys(ReadSource(root, styles)))
            {
                VERIFY_IS_TRUE(fallbacks.contains(key), (styles + L" has no fallback for " + key).c_str());
            }
        }

        if (library.code.empty())
        {
            return;
        }

        // Sizes set in code read keys by name (docking::keys::RowHeight, or the library's own
        // keys::RowHeight); each needs a fallback too, and so does any key written out as text.
        size_t files = 0;

        for (auto const& entry : std::filesystem::directory_iterator(root / library.code))
        {
            if (entry.path().extension() != L".cpp" || entry.path().filename() == std::filesystem::path(library.fallbacks).filename())
            {
                continue;
            }

            files++;
            auto relative = std::filesystem::relative(entry.path(), root);
            auto text = ReadSource(root, relative);

            for (auto const& name : Matches(text, std::wregex(LR"re((?:docking::)?\bkeys::(\w+))re")))
            {
                VERIFY_IS_TRUE(names.contains(name), (relative.wstring() + L" uses keys::" + name + L", which AppearanceKeys.h doesn't have").c_str());
                VERIFY_IS_TRUE(fallbacks.contains(names[name]), (relative.wstring() + L" reads " + names[name] + L" with no fallback").c_str());
            }

            for (auto const& key : Matches(text, std::wregex(LR"re(L"(App[A-Z]\w*)")re")))
            {
                VERIFY_IS_TRUE(fallbacks.contains(key), (relative.wstring() + L" reads " + key + L" with no fallback").c_str());
            }
        }

        VERIFY_IS_TRUE(files >= library.minimumCodeFiles, library.code.c_str());
    }
}
