// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A theme's "resources" in a WinUI 3 app: the brushes XAML takes with {ThemeResource}. Like the
// files in midi-app-shared, this includes the app's own pch.h, which has to bring in the WinUI
// headers (Microsoft.UI.Xaml and Microsoft.UI.Xaml.Media).

#include "ThemeResolver.h"

#include <set>

namespace themeengine
{
    winrt::Windows::UI::Color ToWindowsColor(_In_ Color const& color) noexcept;
    Color FromWindowsColor(_In_ winrt::Windows::UI::Color const& color) noexcept;

    // Where a CSS linear-gradient() angle starts and ends in a box, as XAML's relative points.
    std::pair<winrt::Windows::Foundation::Point, winrt::Windows::Foundation::Point> GradientPoints(_In_ double cssAngle) noexcept;

    // The entries resource dictionaries hold themselves. HasKey and Lookup can't tell: they also
    // search a dictionary's merged and theme dictionaries and WinUI's own theme resources. Listing a
    // dictionary (iterating it) gives only its own keys, so a dictionary that has merged or theme
    // dictionaries is listed, once, and the list kept until Clear.
    class OwnResourceKeys
    {
    public:
        // The dictionary's own value for the key, or null.
        winrt::Windows::Foundation::IInspectable Find(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& dictionary,
            _In_ std::wstring const& key);

        // After the key was put in the dictionary.
        void Added(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& dictionary,
            _In_ std::wstring const& key);

        void Clear() noexcept;

    private:
        std::vector<std::pair<winrt::Microsoft::UI::Xaml::ResourceDictionary, std::set<std::wstring>>> m_lists{};

        // Always empty: a lookup in it finds only WinUI's own theme resources.
        winrt::Microsoft::UI::Xaml::ResourceDictionary m_empty{ nullptr };
    };

    // Sets the brushes a theme names in a resource dictionary's theme dictionaries: the light look's
    // in "Light", the dark look's in "Default" and "Dark". A brush that's already there is recolored
    // where it is, so everything that took it with {ThemeResource} changes with it. A key a later
    // theme leaves out goes back to what it was before any theme set it. A key that wasn't there
    // isn't taken away again, though, because WinUI ends the app when a {ThemeResource} that found
    // the key here can't find it any more. It shows the app's own values instead, for each theme
    // and for high contrast, from a dictionary merged into the host (see ThemeResources in
    // README.md). One object serves one host.
    class XamlThemeResources
    {
    public:
        // True when a key was added or its value replaced, rather than only recolored: an element
        // that took the old one with {ThemeResource} keeps it until the theme changes, so the
        // caller should change the theme and back. The fallback is where XAML finds a key the
        // host doesn't have, normally Application.Resources.
        bool Apply(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& host,
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& fallback,
            _In_ ResolvedTheme const& light,
            _In_ ResolvedTheme const& dark) noexcept;

    private:
        struct Original
        {
            bool WasThere{ false };
            winrt::Windows::Foundation::IInspectable Value{ nullptr };
            std::optional<winrt::Windows::UI::Color> SolidColor{};
            std::vector<std::pair<winrt::Windows::UI::Color, double>> Stops{};
            winrt::Windows::Foundation::Point StartPoint{};
            winrt::Windows::Foundation::Point EndPoint{};
        };

        struct Restored
        {
            // The key's value is a different object now.
            bool Replaced{ false };
            // The app has no value of its own for a key that wasn't there, so the theme's stays.
            bool Kept{ false };
        };

        // True when the key wasn't there before, or held the app's own value.
        bool ApplyOne(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& dictionary,
            _In_ std::wstring const& dictionaryName,
            _In_ std::wstring const& key,
            _In_ ResolvedBackground const& value);

        Restored Restore(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& dictionary,
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& fallback,
            _In_ std::wstring const& dictionaryName,
            _In_ std::wstring const& key,
            _In_ Original const& original);

        // Puts the app's values for a key, for each theme and high contrast, in the kept
        // dictionary. False when WinUI's own theme resources have the key or the app has no value
        // for one of them.
        bool Keep(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& host,
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& fallback,
            _In_ std::wstring const& key);

        // Only once every theme dictionary of the host has the key.
        void Unkeep(_In_ std::wstring const& key);

        // Puts a value in one of the host's theme dictionaries, replacing the one there.
        void PutOwn(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& dictionary,
            _In_ std::wstring const& key,
            _In_ winrt::Windows::Foundation::IInspectable const& value);

        // Lists of own keys, for one Apply.
        OwnResourceKeys m_own{};

        // dictionary name + '\x1F' + key
        std::map<std::wstring, Original> m_originals{};

        // The app's own value, put where a theme's was for a key that wasn't there. It's shared
        // with the app's resources, so a later theme replaces it rather than recoloring it.
        std::map<std::wstring, winrt::Windows::Foundation::IInspectable> m_borrowed{};

        // Merged into the host, so it comes before the host's theme dictionaries. It holds keys
        // themes added and now leave out, with the app's own (shared) values in theme dictionaries
        // for light, dark and high contrast, so WinUI picks one as it would from the app's resources.
        winrt::Microsoft::UI::Xaml::ResourceDictionary m_kept{ nullptr };
        std::set<std::wstring> m_keptKeys{};

        // Always empty: a lookup in it finds only WinUI's own theme resources.
        winrt::Microsoft::UI::Xaml::ResourceDictionary m_empty{ nullptr };
    };
}
