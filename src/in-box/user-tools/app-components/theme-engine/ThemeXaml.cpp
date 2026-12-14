// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ThemeXaml.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace themeengine
{
    namespace
    {
        namespace wux = ::winrt::Microsoft::UI::Xaml;
        namespace wuxm = ::winrt::Microsoft::UI::Xaml::Media;
        namespace wf = ::winrt::Windows::Foundation;

        constexpr double Pi = 3.14159265358979323846;
        constexpr wchar_t Separator = L'\x1F';

        wux::ResourceDictionary ThemeDictionary(wux::ResourceDictionary const& host, std::wstring_view name)
        {
            auto const themes = host.ThemeDictionaries();
            auto const key = winrt::box_value(winrt::hstring{ name });

            if (!themes.HasKey(key))
            {
                return nullptr;
            }

            return themes.Lookup(key).try_as<wux::ResourceDictionary>();
        }

        // ResourceDictionary.Insert fails on a key that's already there, so this replaces instead.
        void Put(wux::ResourceDictionary const& dictionary, std::wstring const& key, wf::IInspectable const& value)
        {
            auto const boxed = winrt::box_value(winrt::hstring{ key });

            if (dictionary.HasKey(boxed))
            {
                dictionary.Remove(boxed);
            }

            dictionary.Insert(boxed, value);
        }

        wf::IInspectable Find(wux::ResourceDictionary const& dictionary, wf::IInspectable const& key)
        {
            return dictionary != nullptr && dictionary.HasKey(key) ? dictionary.Lookup(key) : nullptr;
        }

        // The same resource. A color comes back in a new box from each lookup, so colors compare by
        // value.
        bool Same(wf::IInspectable const& left, wf::IInspectable const& right)
        {
            if (left == nullptr || right == nullptr)
            {
                return left == nullptr && right == nullptr;
            }

            if (auto const leftColor = left.try_as<wf::IReference<winrt::Windows::UI::Color>>())
            {
                auto const rightColor = right.try_as<wf::IReference<winrt::Windows::UI::Color>>();
                return rightColor != nullptr && leftColor.Value() == rightColor.Value();
            }

            return left.as<::IUnknown>() == right.as<::IUnknown>();
        }

        // The theme a lookup is for: a subtree that asked for light or dark, with high contrast on
        // or off.
        enum class Look : uint8_t
        {
            Light,
            Dark,
            HighContrastLight,
            HighContrastDark,
        };

        // The theme dictionary WinUI uses in a resource dictionary for a look, whether or not it has
        // the key. In high contrast, a dictionary with no high-contrast one uses its light or dark one.
        wux::ResourceDictionary ActiveThemeDictionary(wux::ResourceDictionary const& resources, Look look)
        {
            auto const light = look == Look::Light || look == Look::HighContrastLight;

            if (look == Look::HighContrastLight || look == Look::HighContrastDark)
            {
                if (auto theme = ThemeDictionary(resources, light ? L"HighContrastWhite" : L"HighContrastBlack"))
                {
                    return theme;
                }

                if (auto theme = ThemeDictionary(resources, L"HighContrast"))
                {
                    return theme;
                }
            }

            if (auto theme = ThemeDictionary(resources, light ? L"Light" : L"Dark"))
            {
                return theme;
            }

            return ThemeDictionary(resources, L"Default");
        }

        // The value a key has in the app's resources for a look, in the order WinUI looks: a
        // dictionary's own entries, then its merged dictionaries from the last, then the theme
        // dictionary it uses for that look. The caller leaves out keys WinUI's own theme resources
        // have (see IsWinUIKey), because which of those values a look gets can't be read here.
        wf::IInspectable FindAppValue(OwnResourceKeys& own, wux::ResourceDictionary const& resources, std::wstring const& key, Look look, uint32_t depth)
        {
            constexpr uint32_t MaxDepth{ 32 };

            if (resources == nullptr || depth > MaxDepth)
            {
                return nullptr;
            }

            if (auto const value = own.Find(resources, key))
            {
                return value;
            }

            auto const merged = resources.MergedDictionaries();

            for (auto index = merged.Size(); index-- > 0;)
            {
                if (auto found = FindAppValue(own, merged.GetAt(index), key, look, depth + 1))
                {
                    return found;
                }
            }

            return FindAppValue(own, ActiveThemeDictionary(resources, look), key, look, depth + 1);
        }

        // True when WinUI's own theme resources have the key: a lookup in an empty dictionary goes
        // straight to them (and to the app's value for a key they have). They're the resources
        // built into WinUI, such as its system colors and SystemControl* brushes, not the ones
        // XamlControlsResources brings into the app's resources, such as TextFillColor*Brush.
        bool IsWinUIKey(wf::IInspectable const& key, wux::ResourceDictionary const& empty)
        {
            return Find(empty, key) != nullptr;
        }

        // The kept dictionary's theme dictionaries, and the look each one holds the app's value for.
        // In high contrast, WinUI picks "HighContrastWhite" or "HighContrastBlack" for a subtree
        // that asked for light or dark, and "HighContrast" otherwise.
        struct KeptSlot
        {
            wchar_t const* Name;
            Look For;
        };

        constexpr KeptSlot KeptSlots[]
        {
            { L"Light", Look::Light },
            { L"Default", Look::Dark },
            { L"HighContrastWhite", Look::HighContrastLight },
            { L"HighContrastBlack", Look::HighContrastDark },
            { L"HighContrast", Look::HighContrastDark },
        };

        winrt::Windows::UI::Color FirstColor(ResolvedBackground const& value) noexcept
        {
            if (value.Kind == BackgroundKind::Solid || value.Stops.empty())
            {
                return ToWindowsColor(value.Solid);
            }

            return ToWindowsColor(value.Stops.front().Value);
        }

        void SetGradient(wuxm::LinearGradientBrush const& brush, ResolvedBackground const& value)
        {
            auto const stops = brush.GradientStops();
            stops.Clear();

            if (value.Kind == BackgroundKind::Solid || value.Stops.empty())
            {
                for (auto const offset : { 0.0, 1.0 })
                {
                    wuxm::GradientStop stop{};
                    stop.Color(ToWindowsColor(value.Solid));
                    stop.Offset(offset);
                    stops.Append(stop);
                }

                return;
            }

            for (auto const& resolved : value.Stops)
            {
                wuxm::GradientStop stop{};
                stop.Color(ToWindowsColor(resolved.Value));
                stop.Offset(resolved.Position);
                stops.Append(stop);
            }

            auto const [start, end] = GradientPoints(value.Angle);
            brush.StartPoint(start);
            brush.EndPoint(end);
        }

        wuxm::Brush MakeBrush(ResolvedBackground const& value)
        {
            if (value.Kind == BackgroundKind::Linear)
            {
                wuxm::LinearGradientBrush brush{};
                SetGradient(brush, value);
                return brush;
            }

            return wuxm::SolidColorBrush{ FirstColor(value) };
        }
    }

    _Use_decl_annotations_
    winrt::Windows::UI::Color ToWindowsColor(Color const& color) noexcept
    {
        auto const argb = color.ToArgb();
        return { static_cast<uint8_t>(argb >> 24), static_cast<uint8_t>(argb >> 16), static_cast<uint8_t>(argb >> 8), static_cast<uint8_t>(argb) };
    }

    _Use_decl_annotations_
    Color FromWindowsColor(winrt::Windows::UI::Color const& color) noexcept
    {
        return Color::FromRgb8(color.R, color.G, color.B, color.A / 255.0);
    }

    _Use_decl_annotations_
    std::pair<wf::Point, wf::Point> GradientPoints(double cssAngle) noexcept
    {
        // CSS: 0deg points up and the angle turns clockwise; the gradient line runs through the
        // middle and is just long enough to reach the corners.
        auto const radians = cssAngle * Pi / 180.0;
        auto const dx = std::sin(radians);
        auto const dy = -std::cos(radians);
        auto const half = (std::abs(dx) + std::abs(dy)) / 2.0;

        wf::Point const start{ static_cast<float>(0.5 - dx * half), static_cast<float>(0.5 - dy * half) };
        wf::Point const end{ static_cast<float>(0.5 + dx * half), static_cast<float>(0.5 + dy * half) };
        return { start, end };
    }

    _Use_decl_annotations_
    wf::IInspectable OwnResourceKeys::Find(wux::ResourceDictionary const& dictionary, std::wstring const& key)
    {
        if (dictionary == nullptr)
        {
            return nullptr;
        }

        if (m_empty == nullptr)
        {
            m_empty = wux::ResourceDictionary{};
        }

        auto const boxedKey = winrt::box_value(winrt::hstring{ key });

        // Lookup searches a dictionary's own entries first, then its merged dictionaries, then its
        // theme dictionary for the current theme, then WinUI's own theme resources. With no merged
        // or theme dictionaries, and a key WinUI's own resources don't have, all it can find is the
        // dictionary's own entry.
        if (dictionary.MergedDictionaries().Size() == 0 && dictionary.ThemeDictionaries().Size() == 0 && !IsWinUIKey(boxedKey, m_empty))
        {
            return themeengine::Find(dictionary, boxedKey);
        }

        // Otherwise its own keys are listed. That loads any entries it deferred.
        auto list = std::find_if(m_lists.begin(), m_lists.end(), [&dictionary](auto const& listed) { return listed.first == dictionary; });

        if (list == m_lists.end())
        {
            std::set<std::wstring> keys{};

            for (auto const& entry : dictionary)
            {
                if (auto const name = entry.Key().try_as<wf::IReference<winrt::hstring>>())
                {
                    keys.insert(std::wstring{ name.Value() });
                }
            }

            list = m_lists.emplace(m_lists.end(), dictionary, std::move(keys));
        }

        // Lookup finds an own entry before looking anywhere else.
        return list->second.contains(key) ? dictionary.Lookup(boxedKey) : nullptr;
    }

    _Use_decl_annotations_
    void OwnResourceKeys::Added(wux::ResourceDictionary const& dictionary, std::wstring const& key)
    {
        for (auto& [listed, keys] : m_lists)
        {
            if (listed == dictionary)
            {
                keys.insert(key);
            }
        }
    }

    void OwnResourceKeys::Clear() noexcept
    {
        m_lists.clear();
    }

    _Use_decl_annotations_
    bool XamlThemeResources::Apply(wux::ResourceDictionary const& host, wux::ResourceDictionary const& fallback, ResolvedTheme const& light, ResolvedTheme const& dark) noexcept
    {
        auto changedKeys = false;

        try
        {
            if (host == nullptr)
            {
                return false;
            }

            if (m_empty == nullptr)
            {
                m_empty = wux::ResourceDictionary{};
            }

            // Lists from an earlier Apply may be out of date.
            m_own.Clear();

            auto const lightValues = light.Resources();
            auto const darkValues = dark.Resources();

            struct Target
            {
                std::wstring Name{};
                wux::ResourceDictionary Dictionary{ nullptr };
                std::vector<ResolvedResource> const* Values{ nullptr };
            };

            std::vector<Target> targets{};

            if (auto dictionary = ThemeDictionary(host, L"Light"))
            {
                targets.push_back({ L"Light", dictionary, &lightValues });
            }

            for (auto const name : { L"Default", L"Dark" })
            {
                if (auto dictionary = ThemeDictionary(host, name))
                {
                    targets.push_back({ name, dictionary, &darkValues });
                }
            }

            // Every key the theme sets, in any of the host's theme dictionaries.
            std::set<std::wstring> themeKeys{};

            for (auto const& target : targets)
            {
                for (auto const& resource : *target.Values)
                {
                    themeKeys.insert(resource.Key);
                }
            }

            // A key can go in the kept dictionary, which comes before the host's theme dictionaries,
            // only when no theme dictionary of the host has a value of its own for it.
            auto const canKeep = [&](std::wstring const& key)
            {
                for (auto const& target : targets)
                {
                    auto const id = target.Name + Separator + key;
                    auto const original = m_originals.find(id);
                    auto const added = original != m_originals.end() && !original->second.WasThere;

                    if (!added && !m_borrowed.contains(id) && m_own.Find(target.Dictionary, key) != nullptr)
                    {
                        return false;
                    }
                }

                return true;
            };

            auto const keep = [&](std::wstring const& key)
            {
                if (m_keptKeys.contains(key))
                {
                    return true;
                }

                if (!canKeep(key) || !Keep(host, fallback, key))
                {
                    return false;
                }

                // Every theme dictionary of the host has a kept key too, so it can come out of the
                // kept dictionary again without going missing.
                for (auto const& target : targets)
                {
                    if (m_own.Find(target.Dictionary, key) == nullptr)
                    {
                        if (auto const own = FindAppValue(m_own, fallback, key, target.Name == L"Light" ? Look::Light : Look::Dark, 0))
                        {
                            PutOwn(target.Dictionary, key, own);
                            m_borrowed.insert_or_assign(target.Name + Separator + key, own);
                        }
                    }
                }

                changedKeys = true;
                return true;
            };

            for (auto const& target : targets)
            {
                std::set<std::wstring> keys{};

                for (auto const& resource : *target.Values)
                {
                    changedKeys = ApplyOne(target.Dictionary, target.Name, resource.Key, resource.Value) || changedKeys;
                    keys.insert(resource.Key);
                }

                // What an earlier theme set and this one leaves out goes back to how it was.
                auto const prefix = target.Name + Separator;

                for (auto it = m_originals.begin(); it != m_originals.end();)
                {
                    if (!it->first.starts_with(prefix))
                    {
                        ++it;
                        continue;
                    }

                    auto const key = it->first.substr(prefix.size());

                    if (keys.contains(key))
                    {
                        ++it;
                        continue;
                    }

                    // A key the theme added, and leaves out everywhere now, takes the app's own
                    // values from the kept dictionary, high contrast's too.
                    if (!it->second.WasThere && !themeKeys.contains(key) && keep(key))
                    {
                        ++it;
                        continue;
                    }

                    auto const restored = Restore(target.Dictionary, fallback, target.Name, key, it->second);
                    changedKeys = restored.Replaced || changedKeys;
                    it = restored.Kept ? std::next(it) : m_originals.erase(it);
                }
            }

            // A kept key the theme sets again comes out of the kept dictionary, so the host's own
            // theme dictionaries, which all have it, show the theme's value.
            for (auto it = m_keptKeys.begin(); it != m_keptKeys.end();)
            {
                if (!themeKeys.contains(*it))
                {
                    ++it;
                    continue;
                }

                Unkeep(*it);
                changedKeys = true;
                it = m_keptKeys.erase(it);
            }
        }
        catch (...)
        {
        }

        // The lists hold the app's dictionaries, and may be out of date by the next Apply.
        m_own.Clear();
        return changedKeys;
    }

    _Use_decl_annotations_
    bool XamlThemeResources::ApplyOne(wux::ResourceDictionary const& dictionary, std::wstring const& dictionaryName, std::wstring const& key, ResolvedBackground const& value)
    {
        auto const boxedKey = winrt::box_value(winrt::hstring{ key });

        // Only the dictionary's own entry. Lookup would also find the app's and WinUI's values,
        // which are shared, so the theme's value goes in front of them instead.
        auto const existing = m_own.Find(dictionary, key);
        auto const id = dictionaryName + Separator + key;

        // The app's own value, back where an earlier theme's was: shared with the app's
        // resources, so it's replaced, never recolored.
        if (auto const borrowed = m_borrowed.find(id); borrowed != m_borrowed.end())
        {
            auto const stillThere = existing != nullptr && Same(existing, borrowed->second);
            m_borrowed.erase(borrowed);

            if (stillThere)
            {
                m_originals.insert_or_assign(id, Original{});
                auto const isColor = existing.try_as<wf::IReference<winrt::Windows::UI::Color>>() != nullptr;
                PutOwn(dictionary, key, isColor ? winrt::box_value(FirstColor(value)) : MakeBrush(value));
                return true;
            }
        }

        auto const solid = existing != nullptr ? existing.try_as<wuxm::SolidColorBrush>() : nullptr;
        auto const gradient = existing != nullptr ? existing.try_as<wuxm::LinearGradientBrush>() : nullptr;
        auto const boxedColor = existing != nullptr ? existing.try_as<wf::IReference<winrt::Windows::UI::Color>>() : nullptr;

        // A brush of its own that's also WinUI's value for the key, the same object, is shared
        // with everything else that uses the key. It's replaced, never recolored, and put back
        // as it was.
        auto const shared = (solid != nullptr || gradient != nullptr) && Same(existing, Find(m_empty, boxedKey));

        if (!m_originals.contains(id))
        {
            Original original{};
            original.WasThere = existing != nullptr;
            original.Value = existing;

            if (shared)
            {
                // Restore puts Value back.
            }
            else if (solid != nullptr)
            {
                original.SolidColor = solid.Color();
            }
            else if (gradient != nullptr)
            {
                for (auto const& stop : gradient.GradientStops())
                {
                    original.Stops.emplace_back(stop.Color(), stop.Offset());
                }

                original.StartPoint = gradient.StartPoint();
                original.EndPoint = gradient.EndPoint();
            }

            m_originals.emplace(id, std::move(original));
        }

        if (shared)
        {
            PutOwn(dictionary, key, MakeBrush(value));
            return true;
        }

        if (solid != nullptr)
        {
            solid.Color(FirstColor(value));
            return false;
        }

        if (gradient != nullptr)
        {
            SetGradient(gradient, value);
            return false;
        }

        if (boxedColor != nullptr)
        {
            PutOwn(dictionary, key, winrt::box_value(FirstColor(value)));
            return true;
        }

        PutOwn(dictionary, key, MakeBrush(value));
        return true;
    }

    _Use_decl_annotations_
    XamlThemeResources::Restored XamlThemeResources::Restore(wux::ResourceDictionary const& dictionary, wux::ResourceDictionary const& fallback,
        std::wstring const& dictionaryName, std::wstring const& key, Original const& original)
    {
        auto const boxedKey = winrt::box_value(winrt::hstring{ key });

        if (!original.WasThere)
        {
            // Taking the key away isn't safe: a {ThemeResource} keeps the dictionary it found the
            // key through (the host's, or one holding a copy of it) and looks in it again, and WinUI
            // ends the app when the key isn't there any more. So it stays, with the app's own value
            // for this dictionary's theme. Apply uses the kept dictionary instead when it can, which
            // has high contrast's value too. WinUI's own values for its keys can't be read for
            // each theme, so a key it has keeps the theme's value.
            if (IsWinUIKey(boxedKey, m_empty))
            {
                return { false, true };
            }

            auto const own = FindAppValue(m_own, fallback, key, dictionaryName == L"Light" ? Look::Light : Look::Dark, 0);

            if (own == nullptr)
            {
                return { false, true };
            }

            PutOwn(dictionary, key, own);
            m_borrowed.insert_or_assign(dictionaryName + Separator + key, own);
            return { true, false };
        }

        auto const current = m_own.Find(dictionary, key);

        if (original.SolidColor.has_value())
        {
            if (auto const solid = current != nullptr ? current.try_as<wuxm::SolidColorBrush>() : nullptr)
            {
                solid.Color(*original.SolidColor);
                return {};
            }
        }
        else if (!original.Stops.empty())
        {
            if (auto const gradient = current != nullptr ? current.try_as<wuxm::LinearGradientBrush>() : nullptr)
            {
                auto const stops = gradient.GradientStops();
                stops.Clear();

                for (auto const& [color, offset] : original.Stops)
                {
                    wuxm::GradientStop stop{};
                    stop.Color(color);
                    stop.Offset(offset);
                    stops.Append(stop);
                }

                gradient.StartPoint(original.StartPoint);
                gradient.EndPoint(original.EndPoint);
                return {};
            }
        }

        PutOwn(dictionary, key, original.Value);
        return { true, false };
    }

    _Use_decl_annotations_
    bool XamlThemeResources::Keep(wux::ResourceDictionary const& host, wux::ResourceDictionary const& fallback, std::wstring const& key)
    {
        auto const boxedKey = winrt::box_value(winrt::hstring{ key });

        if (IsWinUIKey(boxedKey, m_empty))
        {
            return false;
        }

        std::vector<wf::IInspectable> values{};

        for (auto const& slot : KeptSlots)
        {
            auto own = FindAppValue(m_own, fallback, key, slot.For, 0);

            if (own == nullptr)
            {
                return false;
            }

            values.push_back(std::move(own));
        }

        if (m_kept == nullptr)
        {
            wux::ResourceDictionary kept{};

            for (auto const& slot : KeptSlots)
            {
                kept.ThemeDictionaries().Insert(winrt::box_value(winrt::hstring{ slot.Name }), wux::ResourceDictionary{});
            }

            m_kept = kept;
        }

        // Merged into the host, it's searched before the host's own theme dictionaries.
        auto const merged = host.MergedDictionaries();

        if (uint32_t index{}; !merged.IndexOf(m_kept, index))
        {
            merged.Append(m_kept);
        }

        for (size_t index = 0; index < values.size(); ++index)
        {
            Put(ThemeDictionary(m_kept, KeptSlots[index].Name), key, values[index]);
        }

        m_keptKeys.insert(key);
        return true;
    }

    _Use_decl_annotations_
    void XamlThemeResources::PutOwn(wux::ResourceDictionary const& dictionary, std::wstring const& key, wf::IInspectable const& value)
    {
        Put(dictionary, key, value);
        m_own.Added(dictionary, key);
    }

    _Use_decl_annotations_
    void XamlThemeResources::Unkeep(std::wstring const& key)
    {
        if (m_kept == nullptr)
        {
            return;
        }

        auto const boxedKey = winrt::box_value(winrt::hstring{ key });

        for (auto const& slot : KeptSlots)
        {
            if (auto const theme = ThemeDictionary(m_kept, slot.Name); theme != nullptr && theme.HasKey(boxedKey))
            {
                theme.Remove(boxedKey);
            }
        }
    }
}
