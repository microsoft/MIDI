// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// appearance.json kept in step with a DockManager, and the menu for trying appearance settings.
// See AppearanceFile.h.

#include "pch.h"
#include "AppearanceFile.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockTrace.h"

namespace docking::ui
{
    _Use_decl_annotations_
    AppearanceFile::AppearanceFile(DockManager& dock, std::filesystem::path file) :
        m_dock(dock), m_file(std::move(file))
    {
        // The appearance.* commands save through the file too.
        m_dock.SetAppearanceApplier([this](Appearance const& a) { Apply(a); });
        Watch();
    }

    AppearanceFile::~AppearanceFile()
    {
        m_dock.SetAppearanceApplier({});

        if (m_timer)
        {
            m_timer.Stop();
        }
    }

    Appearance const& AppearanceFile::Current() const
    {
        return m_dock.GetAppearance();
    }

    void AppearanceFile::Load()
    {
        std::error_code ec;
        m_stamp = std::filesystem::last_write_time(m_file, ec);
        std::wstring error;
        auto loaded = LoadAppearance(m_file, &error);

        if (!loaded && std::filesystem::exists(m_file, ec))
        {
            Trace(L"appearance: " + error);
        }

        m_dock.SetAppearance(loaded.value_or(Appearance{}));
    }

    _Use_decl_annotations_
    void AppearanceFile::Apply(Appearance appearance)
    {
        // Keep what the file had that this version doesn't know.
        if (appearance.preserved.empty())
        {
            appearance.preserved = m_dock.GetAppearance().preserved;
        }

        m_dock.SetAppearance(appearance);
        SaveAppearance(m_file, m_dock.GetAppearance());
        std::error_code ec;
        m_stamp = std::filesystem::last_write_time(m_file, ec);
    }

    void AppearanceFile::Watch()
    {
        auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();

        if (!queue)
        {
            return;
        }

        m_timer = queue.CreateTimer();
        m_timer.Interval(std::chrono::seconds(1));
        m_timer.Tick([this](auto&&, auto&&)
            {
                std::error_code ec;
                auto stamp = std::filesystem::last_write_time(m_file, ec);

                if (!ec && stamp != m_stamp)
                {
                    Guarded(L"appearance reload", [&] { Load(); });
                }
            });
        m_timer.Start();
    }

    namespace
    {
        struct MenuState
        {
            std::vector<std::pair<controls::ToggleMenuFlyoutItem, std::function<bool(Appearance const&)>>> checks;

            void Refresh(_In_ Appearance const& a)
            {
                for (auto const& [item, isOn] : checks)
                {
                    item.IsChecked(isOn(a));
                }
            }
        };

        // Menu clicks change the layout after the click is over, never inside it.
        void Later(_In_ std::function<void()> work)
        {
            auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();

            if (!queue || !queue.TryEnqueue([work] { Guarded(L"appearance menu", work); }))
            {
                work();
            }
        }

        std::wstring Wallpaper()
        {
            wchar_t path[MAX_PATH]{};

            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0])
            {
                std::error_code ec;

                if (std::filesystem::exists(path, ec))
                {
                    return path;
                }
            }

            return {};
        }
    }

    _Use_decl_annotations_
    void FillAppearanceMenu(controls::MenuBarItem const& menu, AppearanceFile& file, std::vector<PaneId> examplePanes)
    {
        auto state = std::make_shared<MenuState>();
        auto* filePtr = &file;
        auto items = menu.Items();

        auto check = [&](controls::MenuFlyoutSubItem const& parent, std::wstring const& text, std::function<bool(Appearance const&)> isOn, std::function<void(Appearance&)> change)
        {
            controls::ToggleMenuFlyoutItem item;
            item.Text(text);
            item.Click([filePtr, state, change](auto&&, auto&&)
                {
                    Appearance a = filePtr->Current();
                    change(a);
                    Later([filePtr, a] { filePtr->Apply(a); });
                });
            parent.Items().Append(item);
            state->checks.emplace_back(item, std::move(isOn));
        };

        auto sub = [&](std::wstring const& title)
        {
            controls::MenuFlyoutSubItem s;
            s.Text(title);
            items.Append(s);
            return s;
        };

        auto density = sub(text::Get(L"DensityLabel"));

        for (auto const& [name, level] : { std::pair{ text::Get(L"DensityMax"), Density::Max }, std::pair{ text::Get(L"MenuCompactDefault"), Density::Compact }, std::pair{ text::Get(L"DensityStandard"), Density::Standard }, std::pair{ text::Get(L"DensityTouch"), Density::Touch } })
        {
            check(density, name, [level](Appearance const& a) { return a.density == level; }, [level](Appearance& a) { a.density = level; });
        }

        density.Items().Append(controls::MenuFlyoutSeparator());
        check(density, text::Get(L"TouchInTabletLabel"), [](Appearance const& a) { return a.touchInTabletPosture; }, [](Appearance& a) { a.touchInTabletPosture = !a.touchInTabletPosture; });

        auto spacing = sub(text::Get(L"PaneSpacingLabel"));

        for (double gap : { 0.0, 4.0, 12.0 })
        {
            check(spacing, gap == 4 ? text::Format(L"MenuEpxDefault", { std::format(L"{}", gap) }) : text::Format(L"MenuEpx", { std::format(L"{}", gap) }), [gap](Appearance const& a) { return a.paneSpacing == gap; }, [gap](Appearance& a) { a.paneSpacing = gap; });
        }

        auto corners = sub(text::Get(L"MenuCorners"));
        check(corners, text::Get(L"MenuCornersSquare"), [](Appearance const& a) { return a.cornerRadius == 0; }, [](Appearance& a) { a.cornerRadius = 0; });
        check(corners, text::Get(L"MenuCornersMedium"), [](Appearance const& a) { return a.cornerRadius == 6; }, [](Appearance& a) { a.cornerRadius = 6; });

        auto backdrop = sub(text::Get(L"BackdropLabel"));
        check(backdrop, text::Get(L"MenuBackdropThemeDefault"), [](Appearance const& a) { return a.backdrop.kind == BackdropKind::Theme; }, [](Appearance& a) { a.backdrop.kind = BackdropKind::Theme; });
        check(backdrop, text::Get(L"MenuBackdropDeepPurple"), [](Appearance const& a) { return a.backdrop.kind == BackdropKind::Color; }, [](Appearance& a) { a.backdrop.kind = BackdropKind::Color; a.backdrop.color = 0xFF2A2440; });

        if (auto wallpaper = Wallpaper(); !wallpaper.empty())
        {
            check(backdrop, text::Get(L"MenuBackdropWallpaper"), [](Appearance const& a) { return a.backdrop.kind == BackdropKind::Picture; }, [wallpaper](Appearance& a)
                {
                    a.backdrop.kind = BackdropKind::Picture;

                    if (a.backdrop.picture.empty())
                    {
                        a.backdrop.picture = wallpaper;
                    }
                });
        }

        check(backdrop, text::Get(L"BackdropMica"), [](Appearance const& a) { return a.backdrop.kind == BackdropKind::Mica; }, [](Appearance& a) { a.backdrop.kind = BackdropKind::Mica; });

        if (file.Dock().OffersAcrylic())
        {
            check(backdrop, text::Get(L"BackdropAcrylic"), [](Appearance const& a) { return a.backdrop.kind == BackdropKind::Acrylic; }, [](Appearance& a) { a.backdrop.kind = BackdropKind::Acrylic; });
        }
        backdrop.Items().Append(controls::MenuFlyoutSeparator());

        for (auto const& [name, fit] : { std::pair{ text::Get(L"MenuPictureFillsDefault"), PictureFit::Fill }, std::pair{ text::Get(L"MenuPictureTiles"), PictureFit::Tile } })
        {
            check(backdrop, name, [fit](Appearance const& a) { return a.backdrop.fit == fit; }, [fit](Appearance& a) { a.backdrop.fit = fit; });
        }

        auto fonts = sub(text::Get(L"MenuTabAndTitleText"));
        check(fonts, text::Get(L"MenuFontsSmall"), [](Appearance const& a) { return a.Font(FontPlace::Tabs).size == 0 && a.Font(FontPlace::TitleBars).size == 0; },
            [](Appearance& a) { a.Font(FontPlace::Tabs).size = 0; a.Font(FontPlace::TitleBars).size = 0; });
        check(fonts, text::Get(L"MenuFontsLarger"), [](Appearance const& a) { return a.Font(FontPlace::Tabs).size == 12; },
            [](Appearance& a) { a.Font(FontPlace::Tabs).size = 12; a.Font(FontPlace::TitleBars).size = 12; });

        items.Append(controls::MenuFlyoutSeparator());

        if (!examplePanes.empty())
        {
            controls::ToggleMenuFlyoutItem small;
            small.Text(text::Get(L"MenuSmallPanesExample"));
            auto panes = examplePanes;
            auto isOn = [panes](Appearance const& a) { return a.FindPane(panes.front()) != nullptr; };
            small.Click([filePtr, state, panes, isOn](auto&&, auto&&)
                {
                    Appearance a = filePtr->Current();
                    bool on = !isOn(a);

                    for (auto const& id : panes)
                    {
                        if (on)
                        {
                            a.panes.insert_or_assign(id, PaneLook{ L"", 11, 9, 0xFFE8A33D, Density::Max });
                        }
                        else
                        {
                            a.panes.erase(id);
                        }
                    }

                    Later([filePtr, a] { filePtr->Apply(a); });
                });
            items.Append(small);
            state->checks.emplace_back(small, isOn);
        }

        controls::MenuFlyoutItem reload;
        reload.Text(text::Get(L"MenuReloadAppearance"));
        reload.Click([filePtr, state](auto&&, auto&&)
            {
                Later([filePtr] { filePtr->Load(); });
            });
        items.Append(reload);

        controls::MenuFlyoutItem defaults;
        defaults.Text(text::Get(L"MenuUseDefaults"));
        defaults.Click([filePtr, state](auto&&, auto&&)
            {
                Appearance a;
                a.preserved = filePtr->Current().preserved;
                Later([filePtr, a] { filePtr->Apply(a); });
            });
        items.Append(defaults);

        state->Refresh(file.Current());
        file.Dock().AppearanceChanged([state](Appearance const& a) { state->Refresh(a); });
    }
}
