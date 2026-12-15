// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The look of the windows the docking library makes for torn-off panes: the same theme, backdrop
// and colors as the patch window, kept up to date when the customer changes them.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogColors.h"
#include "DockManager.h"
#include "HostAppearance.h"

namespace patchbay = ::midipatchbay;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // One torn-off window's backdrop, and what keeps it current.
        struct FloatingAppearance
        {
            midiapp::WindowChrome Chrome{};
            controls::Grid Root{ nullptr };
            controls::Grid Backdrop{ nullptr };
            controls::Grid Layers{ nullptr };
            xaml::FrameworkElement::ActualThemeChanged_revoker ThemeChanged{};
            bool Attached{ true };

            void Refresh()
            {
                if (!Attached)
                {
                    return;
                }

                Chrome.ApplyTheme();
                Chrome.ApplyBackdrop();
                midiapp::ColorDialogs(Root);
            }

            void Detach() noexcept
            {
                if (!std::exchange(Attached, false))
                {
                    return;
                }

                ThemeChanged.revoke();
                Chrome.Shutdown();

                try
                {
                    uint32_t index{};

                    if (Layers != nullptr && Backdrop != nullptr && Backdrop.Children().IndexOf(Layers, index))
                    {
                        Backdrop.Children().RemoveAt(index);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to take the backdrop off a torn-off window.")
            }
        };
    }

    _Use_decl_annotations_
    std::function<void()> MainWindow::AttachHostAppearance(docking::ui::HostAppearanceTarget const& target)
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);
        THROW_HR_IF(E_INVALIDARG, target.window == nullptr || target.root == nullptr);

        auto const id = target.id;
        auto const root = winrt::make_weak(target.root);

        // So a key pressed in this window can be checked against what has focus there.
        m_hostRoots.insert_or_assign(id, root);

        auto forget = wil::scope_exit([&]() noexcept
            {
                if (auto const found = m_hostRoots.find(id); found != m_hostRoots.end() && found->second.get() == root.get())
                {
                    m_hostRoots.erase(found);
                }
            });

        if (target.isMain)
        {
            // The patch window already has its own look (InitializeWindowChrome).
            forget.release();

            return [weak = get_weak(), id, root]() noexcept
                {
                    if (auto const window = weak.get())
                    {
                        if (auto const found = window->m_hostRoots.find(id);
                            found != window->m_hostRoots.end() && found->second.get() == root.get())
                        {
                            window->m_hostRoots.erase(found);
                        }
                    }
                };
        }

        THROW_HR_IF(E_INVALIDARG, target.backdropLayer == nullptr);

        auto host = std::make_shared<FloatingAppearance>();
        host->Root = target.root;
        host->Backdrop = target.backdropLayer;
        host->Layers = controls::Grid{};
        host->Layers.IsHitTestVisible(false);
        xaml::Automation::AutomationProperties::SetAccessibilityView(host->Layers, xaml::Automation::Peers::AccessibilityView::Raw);

        auto undo = wil::scope_exit([&]() noexcept { host->Detach(); });

        host->Backdrop.Children().Append(host->Layers);

        // The same fill as the patch window, following it when the customer changes it.
        controls::Border fill{};
        controls::Border tint{};
        xaml::Data::Binding binding{};
        binding.Source(WindowFill());
        binding.Path(xaml::PropertyPath{ L"Background" });
        binding.Mode(xaml::Data::BindingMode::OneWay);
        fill.SetBinding(controls::Border::BackgroundProperty(), binding);
        host->Layers.Children().Append(fill);
        host->Layers.Children().Append(tint);

        midiapp::WindowChromeElements elements{};
        elements.Window = target.window;
        elements.Root = target.root;
        elements.Fill = fill;
        elements.Tint = tint;

        winrt::check_hresult(host->Chrome.InitializeAppearance(elements, patchbay::AppSettings::Current()));
        midiapp::ColorDialogs(target.root);

        // Raised by the root, so the restyle runs on its own turn rather than inside a control's
        // event.
        host->ThemeChanged = target.root.ActualThemeChanged(winrt::auto_revoke,
            [weakHost = std::weak_ptr<FloatingAppearance>{ host }](auto&&, auto&&)
            {
                try
                {
                    if (auto const attached = weakHost.lock(); attached != nullptr && attached->Attached)
                    {
                        attached->Chrome.ApplyBackdrop();
                        midiapp::ColorDialogs(attached->Root);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to follow the theme in a torn-off window.")
            });

        auto refresher = std::make_shared<std::function<void()>>(
            [weakHost = std::weak_ptr<FloatingAppearance>{ host }]()
            {
                if (auto const attached = weakHost.lock())
                {
                    attached->Refresh();
                }
            });

        m_hostAppearanceRefreshers.push_back(refresher);

        undo.release();
        forget.release();

        return [weak = get_weak(), id, root, host, refresher]() mutable noexcept
            {
                try
                {
                    if (auto const window = weak.get())
                    {
                        if (auto const found = window->m_hostRoots.find(id);
                            found != window->m_hostRoots.end() && found->second.get() == root.get())
                        {
                            window->m_hostRoots.erase(found);
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to forget a torn-off window.")

                refresher.reset();

                if (auto const attached = std::exchange(host, nullptr))
                {
                    attached->Detach();
                }
            };
    }

    void MainWindow::ApplyHostAppearance() noexcept
    {
        try
        {
            // A copy: a refresher can't add or remove others, but this stays safe if one ever does.
            auto refreshers = m_hostAppearanceRefreshers;

            std::erase_if(m_hostAppearanceRefreshers, [](auto const& weakRefresher) { return weakRefresher.expired(); });

            for (auto const& weakRefresher : refreshers)
            {
                if (auto const refresher = weakRefresher.lock(); refresher != nullptr && *refresher)
                {
                    try
                    {
                        (*refresher)();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update a torn-off window's look.")
                }
            }

            // Always on top is the title bar's pin while docked.
            if (auto const manager = m_dockManager.get(); manager != nullptr && !m_closing)
            {
                auto const onTop = patchbay::AppSettings::Current().AlwaysOnTop();

                if (auto const* main = manager->Current().MainWindow(); main != nullptr && main->pinned != onTop)
                {
                    manager->SetPinned(main->id, onTop);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the torn-off windows' look.")
    }
}
