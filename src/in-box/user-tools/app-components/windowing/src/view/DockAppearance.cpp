// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Appearance in the view: the appearance dictionary every library reads (AppearanceKeys.h plus
// WinUI's own keys), applying it live to every window and pane, per-pane overrides on the root
// the library wraps around each pane's content, and smooth rounded corners.

#include "pch.h"
#include "DockManager.h"
#include "DockControls.h"
#include "HostWindow.h"
#include "AppearanceXaml.h"
#include "DockTrace.h"

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>

namespace docking::ui
{
    namespace
    {
        constexpr wchar_t const* ThemeNames[] = { L"Default", L"Light", L"HighContrast" };

        xaml::ResourceDictionary& AppDictionary()
        {
            static xaml::ResourceDictionary dictionary{ nullptr };
            return dictionary;
        }

        std::function<void(std::wstring const&)>& Reporter()
        {
            static std::function<void(std::wstring const&)> reporter;
            return reporter;
        }

        foundation::IInspectable Find(_In_ xaml::ResourceDictionary const& d, _In_ foundation::IInspectable const& key)
        {
            if (d.HasKey(key))
            {
                return d.Lookup(key);
            }

            for (auto name : ThemeNames)
            {
                auto themeKey = winrt::box_value(name);

                if (d.ThemeDictionaries().HasKey(themeKey))
                {
                    if (auto theme = d.ThemeDictionaries().Lookup(themeKey).try_as<xaml::ResourceDictionary>(); theme && theme.HasKey(key))
                    {
                        return theme.Lookup(key);
                    }
                }
            }

            auto merged = d.MergedDictionaries();

            for (int32_t i = static_cast<int32_t>(merged.Size()) - 1; i >= 0; i--)
            {
                if (auto found = Find(merged.GetAt(static_cast<uint32_t>(i)), key))
                {
                    return found;
                }
            }

            return nullptr;
        }

        // The appearance as a dictionary. A value WinUI won't take can't stop the app: the defaults
        // are used instead, and failing those an empty dictionary (WinUI's own sizes).
        xaml::ResourceDictionary LoadAppearanceDictionary(_In_ Appearance const& appearance, _In_opt_ std::wstring const* pane)
        {
            try
            {
                return xaml::Markup::XamlReader::Load(AppearanceResourcesXaml(appearance, pane)).as<xaml::ResourceDictionary>();
            }
            catch (winrt::hresult_error const& e)
            {
                ReportResourceError(std::format(L"The appearance didn't load (0x{:08X} {}); using the defaults.", static_cast<uint32_t>(e.code()), std::wstring(e.message())));
            }

            try
            {
                return xaml::Markup::XamlReader::Load(AppearanceResourcesXaml(Appearance{}, pane)).as<xaml::ResourceDictionary>();
            }
            catch (winrt::hresult_error const& e)
            {
                ReportResourceError(std::format(L"The default appearance didn't load either (0x{:08X} {}).", static_cast<uint32_t>(e.code()), std::wstring(e.message())));
            }

            return xaml::ResourceDictionary();
        }

        // New values into the installed dictionary's theme dictionaries, so the dictionary (and the
        // menu styles that read it) stay the same objects.
        void CopyThemeValues(_In_ xaml::ResourceDictionary const& from, _In_ xaml::ResourceDictionary const& to)
        {
            for (auto name : ThemeNames)
            {
                auto themeKey = winrt::box_value(name);

                if (!from.ThemeDictionaries().HasKey(themeKey))
                {
                    continue;
                }

                auto source = from.ThemeDictionaries().Lookup(themeKey).as<xaml::ResourceDictionary>();

                if (!to.ThemeDictionaries().HasKey(themeKey))
                {
                    to.ThemeDictionaries().Insert(themeKey, xaml::ResourceDictionary());
                }

                auto target = to.ThemeDictionaries().Lookup(themeKey).as<xaml::ResourceDictionary>();
                std::vector<foundation::IInspectable> gone;

                for (auto const& pair : target)
                {
                    if (!source.HasKey(pair.Key()))
                    {
                        gone.push_back(pair.Key());
                    }
                }

                for (auto const& key : gone)
                {
                    target.Remove(key);
                }

                for (auto const& pair : source)
                {
                    target.Insert(pair.Key(), pair.Value());
                }
            }
        }
        // A brush WinUI defines per theme, as that theme has it.
        foundation::IInspectable FindInTheme(_In_ xaml::ResourceDictionary const& d, _In_ foundation::IInspectable const& key, _In_ foundation::IInspectable const& theme)
        {
            if (d.ThemeDictionaries().HasKey(theme))
            {
                if (auto dictionary = d.ThemeDictionaries().Lookup(theme).try_as<xaml::ResourceDictionary>(); dictionary && dictionary.HasKey(key))
                {
                    return dictionary.Lookup(key);
                }
            }

            auto merged = d.MergedDictionaries();

            for (int32_t i = static_cast<int32_t>(merged.Size()) - 1; i >= 0; i--)
            {
                if (auto found = FindInTheme(merged.GetAt(static_cast<uint32_t>(i)), key, theme))
                {
                    return found;
                }
            }

            return nullptr;
        }

        // The label over a box (a TextBox's or ComboBox's Header) in the secondary text color, so it
        // reads as a label rather than content. Each theme's own brush is used, so Light and Dark
        // both look right and High Contrast keeps the system's colors.
        xaml::ResourceDictionary FieldHeaderBrushes()
        {
            xaml::ResourceDictionary out;
            auto app = xaml::Application::Current();

            if (!app)
            {
                return out;
            }

            constexpr wchar_t const* HeaderKeys[] = {
                L"TextControlHeaderForeground", L"ComboBoxHeaderForeground", L"RadioButtonsHeaderForeground",
                L"SliderHeaderForeground", L"ToggleSwitchHeaderForeground" };

            for (auto name : { L"Default", L"Light" })
            {
                auto theme = winrt::box_value(name);
                auto secondary = FindInTheme(app.Resources(), winrt::box_value(L"TextFillColorSecondaryBrush"), theme);

                if (!secondary)
                {
                    ReportResourceError(std::format(L"The {} theme has no TextFillColorSecondaryBrush; field labels keep WinUI's color.", name));
                    continue;
                }

                xaml::ResourceDictionary themed;

                for (auto key : HeaderKeys)
                {
                    themed.Insert(winrt::box_value(key), secondary);
                }

                out.ThemeDictionaries().Insert(theme, themed);
            }

            return out;
        }

        void BaseImplicitStyles(_In_ xaml::ResourceDictionary const& d)
        {
            std::vector<foundation::IInspectable> unbased;

            for (auto const& pair : d)
            {
                auto style = pair.Value().try_as<xaml::Style>();

                if (!style || style.BasedOn())
                {
                    continue;
                }

                std::wstring name(style.TargetType().Name);
                auto dot = name.find_last_of(L'.');
                std::wstring shortName = dot == std::wstring::npos ? name : name.substr(dot + 1);
                auto basedOn = FindAppResource((L"Default" + shortName + L"Style").c_str()).try_as<xaml::Style>();

                // Some of WinUI's own styles (NumberBox's) have no "Default...Style" key, only their type.
                if (!basedOn)
                {
                    if (auto app = xaml::Application::Current())
                    {
                        basedOn = Find(app.Resources(), winrt::box_value(style.TargetType())).try_as<xaml::Style>();

                        if (!basedOn)
                        {
                            basedOn = Find(app.Resources(), winrt::box_value(winrt::hstring{ name })).try_as<xaml::Style>();
                        }
                    }
                }

                if (basedOn)
                {
                    style.BasedOn(basedOn);
                }
                else
                {
                    unbased.push_back(pair.Key());
                }
            }

            for (auto const& key : unbased)
            {
                d.Remove(key);
            }
        }
    }

    _Use_decl_annotations_
    foundation::IInspectable FindAppResource(wchar_t const* key)
    {
        auto app = xaml::Application::Current();
        return app ? Find(app.Resources(), winrt::box_value(key)) : nullptr;
    }

    _Use_decl_annotations_
    void SetResourceErrorReporter(std::function<void(std::wstring const&)> reporter)
    {
        Reporter() = std::move(reporter);
    }

    _Use_decl_annotations_
    void ReportResourceError(std::wstring const& text)
    {
        Trace(text);

        if (Reporter())
        {
            Reporter()(text);
        }
    }

    _Use_decl_annotations_
    void InstallAppearanceResources(Appearance const& appearance)
    {
        auto fresh = LoadAppearanceDictionary(appearance, nullptr);

        if (!AppDictionary())
        {
            try
            {
                BaseImplicitStyles(fresh);
            }
            catch (winrt::hresult_error const& e)
            {
                ReportResourceError(std::format(L"The menu styles couldn't be based on WinUI's (0x{:08X}).", static_cast<uint32_t>(e.code())));
            }

            AppDictionary() = fresh;
            xaml::Application::Current().Resources().MergedDictionaries().Append(fresh);

            try
            {
                xaml::Application::Current().Resources().MergedDictionaries().Append(FieldHeaderBrushes());
            }
            catch (winrt::hresult_error const& e)
            {
                ReportResourceError(std::format(L"The field label colors couldn't be set (0x{:08X}).", static_cast<uint32_t>(e.code())));
            }

            return;
        }

        CopyThemeValues(fresh, AppDictionary());
    }
    _Use_decl_annotations_
    void RoundCorners(xaml::FrameworkElement const& element, double radius)
    {
        auto visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(element);

        if (radius <= 0)
        {
            visual.Clip(nullptr);
            return;
        }

        auto compositor = visual.Compositor();
        auto geometry = compositor.CreateRoundedRectangleGeometry();
        geometry.CornerRadius({ static_cast<float>(radius), static_cast<float>(radius) });
        geometry.Size({ static_cast<float>(element.ActualWidth()), static_cast<float>(element.ActualHeight()) });
        visual.Clip(compositor.CreateGeometricClip(geometry));
        element.SizeChanged([geometry](auto&&, xaml::SizeChangedEventArgs const& args)
            {
                geometry.Size({ args.NewSize().Width, args.NewSize().Height });
            });
    }

    // -------------------------------------------------------------------- DockManager

    _Use_decl_annotations_
    xaml::UIElement DockManager::WrapPaneContent(PaneId const& pane, xaml::UIElement const& content)
    {
        controls::ContentControl root;
        root.IsTabStop(false);
        root.UseSystemFocusVisuals(false);
        root.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        root.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
        root.Content(content);
        ApplyPaneLook(pane, root);
        return root;
    }

    _Use_decl_annotations_
    void DockManager::ApplyPaneLook(PaneId const& pane, xaml::UIElement const& element)
    {
        auto root = element.try_as<controls::ContentControl>();

        if (!root)
        {
            return;
        }

        // Text inside that doesn't set its own font inherits the pane's; anything that reads the
        // appearance keys from inside the pane finds the pane's own values first.
        auto look = m_shown.ResolvePane(pane);
        root.FontSize(look.text.size);
        root.FontFamily(media::FontFamily(look.text.family));
        root.Resources(look.overridden ? LoadAppearanceDictionary(m_shown, &pane) : xaml::ResourceDictionary());
    }

    void DockManager::RefreshThemeResources()
    {
        // WinUI looks {ThemeResource} values up again when the theme changes, not when a dictionary
        // value does; flipping the theme and back in the same frame makes it look again.
        for (auto const& [id, host] : m_hosts)
        {
            if (auto root = host->Root().try_as<xaml::FrameworkElement>())
            {
                auto requested = root.RequestedTheme();
                root.RequestedTheme(root.ActualTheme() == xaml::ElementTheme::Dark ? xaml::ElementTheme::Light : xaml::ElementTheme::Dark);
                root.RequestedTheme(requested);
            }
        }
    }

    void DockManager::ReportUnmatchedPanes()
    {
        std::vector<std::wstring> ids(m_paneOrder.begin(), m_paneOrder.end());
        std::wstring known;

        for (auto const& id : ids)
        {
            known += (known.empty() ? L"" : L", ") + id;
        }

        for (auto const& key : UnmatchedPaneKeys(m_appearance, ids))
        {
            if (!m_reportedPaneKeys.insert(key).second)
            {
                continue;
            }

            // Ids match exactly; a prefix such as "pane:" is not taken off.
            std::wstring text = L"The appearance has a look for pane \"" + key + L"\", which isn't a pane here, so it isn't used.";
            auto colon = key.find(L':');

            if (colon != std::wstring::npos && m_panes.contains(key.substr(colon + 1)))
            {
                text += L" Did you mean \"" + key.substr(colon + 1) + L"\"?";
            }

            ReportResourceError(text + L" Pane ids: " + known + L".");
        }
    }

    void DockManager::ApplyAppearanceToWindows()
    {
        ReportUnmatchedPanes();
        InstallAppearanceResources(m_shown);

        for (auto const& [pane, content] : m_content)
        {
            ApplyPaneLook(pane, content);
        }

        for (auto const& [id, host] : m_hosts)
        {
            host->ApplyAppearance(m_shown, m_sizes);
        }

        // A refused rebuild keeps the hosts as they are; the next rebuild uses the new appearance.
        if (m_started)
        {
            SyncChange(DockTransitionKind::Rebuild, {}, {});
        }

        RefreshThemeResources();

        // Bars' content takes its new size only after layout; their rows follow by themselves, and
        // the splits refit once that has happened.
        if (auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread())
        {
            queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [this] { Guarded(L"refit splits", [this] { RefitAllSplits(); }); });
        }

        auto handlers = m_appearanceHandlers;

        for (auto const& [token, handler] : handlers)
        {
            CallApp(handler, m_shown);
        }
    }

    _Use_decl_annotations_
    void DockManager::SetAppearance(Appearance appearance)
    {
        if (m_options.attachHostAppearance) appearance.backdrop = m_appearance.backdrop;
        appearance.Clamp();
        m_appearance = std::move(appearance);
        UpdateShownAppearance();
        ApplyAppearanceToWindows();
    }

    _Use_decl_annotations_
    void DockManager::SetPaneLook(PaneId const& pane, PaneLook const& look)
    {
        if (look.IsEmpty())
        {
            m_appearance.panes.erase(pane);
        }
        else
        {
            m_appearance.panes.insert_or_assign(pane, look);
        }

        m_appearance.Clamp();
        UpdateShownAppearance();
        ReportUnmatchedPanes();

        if (auto found = m_content.find(pane); found != m_content.end())
        {
            ApplyPaneLook(pane, found->second);
        }

        // The tab's title size and color are built with the tab.
        // A refused rebuild keeps the hosts as they are; the next rebuild uses the new appearance.
        if (m_started)
        {
            SyncChange(DockTransitionKind::Rebuild, {}, {});
        }

        RefreshThemeResources();

        auto handlers = m_appearanceHandlers;

        for (auto const& [token, handler] : handlers)
        {
            CallApp(handler, m_shown);
        }
    }

    std::vector<std::pair<PaneId, std::wstring>> DockManager::RegisteredPanes() const
    {
        std::vector<std::pair<PaneId, std::wstring>> out;

        for (auto const& id : m_paneOrder)
        {
            out.emplace_back(id, PaneTitle(id));
        }

        return out;
    }

    _Use_decl_annotations_
    winrt::event_token DockManager::PanesRegistered(std::function<void()> handler)
    {
        int64_t token = m_nextToken++;
        m_registeredHandlers.insert_or_assign(token, std::move(handler));
        return winrt::event_token{ token };
    }

    _Use_decl_annotations_
    void DockManager::PanesRegistered(winrt::event_token token)
    {
        m_registeredHandlers.erase(token.value);
    }

    _Use_decl_annotations_
    winrt::event_token DockManager::AppearanceChanged(std::function<void(Appearance const&)> handler)
    {
        int64_t token = m_nextToken++;
        m_appearanceHandlers.insert_or_assign(token, std::move(handler));
        return winrt::event_token{ token };
    }

    _Use_decl_annotations_
    void DockManager::AppearanceChanged(winrt::event_token token)
    {
        m_appearanceHandlers.erase(token.value);
    }
}
