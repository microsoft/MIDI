// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Reads text from the app's resource index (resources.pri, or <app>.pri next to an unpackaged app)
// instead of the loose .resw files. Include this from a Windows App SDK app, not from a library: it
// needs the Windows App SDK's resource API, and CommandKit itself doesn't.
//
// A packaged app must call UseAppResources() once at startup, before any window is built, because
// the loose .resw files aren't deployed with the package. Every library that uses CommandKit's
// strings layer (CommandKit, the docking view, the shortcuts view, the Settings view) reads through
// the same lookup, so one call covers all of them.

#pragma once

#include <wil/cppwinrt.h>
#include <wil/result_macros.h>
#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>

#include "Strings.h"

namespace commandkit::strings
{
    // Installs a lookup that reads <map>/<key> from the app's resources, and falls back to the
    // .resw files next to the app for anything the resources don't have. Leaves the default lookup
    // in place if the app has no resource index.
    inline void UseAppResources() noexcept
    {
        try
        {
            namespace resources = winrt::Microsoft::Windows::ApplicationModel::Resources;

            resources::ResourceManager manager;
            auto main = manager.MainResourceMap();
            auto fallback = ReswFolderLookup(DefaultReswFolder());

            SetLookup([main, fallback](std::wstring_view map, std::wstring_view key) -> std::optional<std::wstring>
            {
                try
                {
                    if (auto subtree = main.TryGetSubtree(winrt::hstring(map)))
                    {
                        if (auto candidate = subtree.TryGetValue(winrt::hstring(key)))
                        {
                            return std::wstring(candidate.ValueAsString());
                        }
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                return fallback ? fallback(map, key) : std::nullopt;
            });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
