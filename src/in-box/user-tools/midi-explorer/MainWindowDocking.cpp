// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DetachFromParent.h"
#include "DialogColors.h"
#include "DockManager.h"
#include "ExplorerDocking.h"
#include "LayoutStore.h"
#include "StringResources.h"
#include "resource.h"

namespace native = ::midiexplorer;
namespace res = ::midiexplorer::resources;

namespace winrt::midiexplorer::implementation
{
    namespace
    {
        // Explorer has already restored the main window. The layout owns only the floating one.
        void KeepMainPlacement(_Inout_ docking::Layout& layout, _In_ xaml::Window const& window, _In_ HWND hwnd)
        {
            auto const saved = midiapp::WindowChrome::CapturePlacement(window);
            THROW_HR_IF(E_HANDLE, !saved.Valid || !hwnd);

            // CapturePlacement returns workspace coordinates. Docking uses screen coordinates.
            MONITORINFOEXW monitor{};
            monitor.cbSize = sizeof(monitor);
            THROW_IF_WIN32_BOOL_FALSE(::GetMonitorInfoW(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor));
            auto const& screen = monitor.rcMonitor;
            docking::Placement place{};
            place.bounds = { saved.X + monitor.rcWork.left - screen.left, saved.Y + monitor.rcWork.top - screen.top,
                saved.Width, saved.Height };
            place.monitor = monitor.szDevice;
            place.monitorRect = { screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top };
            place.dpi = ::GetDpiForWindow(hwnd);
            place.maximized = saved.Maximized;
            auto const id = layout.MainWindow()->id;
            layout.SetPlacement(id, place);
            layout.SetPinned(id, native::AppSettings::Current().AlwaysOnTop());
        }
    }

    void MainWindow::StartDocking() noexcept
    {
        try
        {
            auto initial = native::DefaultExplorerLayout();
            bool restoring = false;
            try
            {
                wil::unique_cotaskmem_string local{};
                THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, local.put()));
                auto const folder = std::filesystem::path{ local.get() } / L"Microsoft" / L"Windows MIDI Explorer" / L"Layouts";
                auto store = std::make_shared<docking::LayoutStore>(std::filesystem::path{}, folder);
                auto last = store->ReadLast();
                if (last.layout && native::RestoreExplorerLayout(*last.layout))
                {
                    initial = std::move(*last.layout);
                    restoring = true;
                }

                if (restoring || last.status == docking::LastLayoutStatus::Missing)
                {
                    m_layoutStore = std::move(store);
                }
                else
                {
                    MIDIAPP_LOG_WARNING(std::format(L"Leaving the unusable Explorer layout unchanged ({}): {}",
                        static_cast<int>(last.status), last.error).c_str());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to read the Explorer layout. Using the default without saving over it.")

            auto const weak = get_weak();
            auto const extras = TitleExtras();
            auto const viewport = ExplorerViewport();
            docking::ui::DockOptions options{};
            options.appName = std::wstring{ res::GetString(L"AppDisplayName") };
            options.mainWindow = *this;
            options.mainContentHost = ShellContentHost();
            options.commands = &m_commands;
            options.floatWidth = 1000;
            options.floatHeight = 720;
            options.fillSingleFloatingTab = true;
            options.defaultLayout = native::DefaultExplorerLayout;
            options.mainTitleTrailingContent = [extras]()
            {
                midiapp::DetachFromParent(extras);
                return extras;
            };
            options.attachHostAppearance = [weak](docking::ui::HostAppearanceTarget const& target)
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
                return window->AttachHostAppearance(target);
            };
            options.mayTransition = [](docking::DockTransition const& change)
            {
                return !change.canRefuse || native::ExplorerInMainWindow(change.after);
            };
            options.transitionFinished = [weak](docking::DockTransition const& change, docking::DockTransitionOutcome outcome)
            {
                if (outcome == docking::DockTransitionOutcome::RolledBack) { return; }
                auto const pane = change.Find(native::BuilderPaneId);
                if (pane && !pane->shownAfter)
                {
                    if (auto const window = weak.get()) { window->m_builder.StopLearning(); }
                }
            };
            options.layoutChanged = [weak]()
            {
                if (auto const window = weak.get(); window && !window->m_closing && window->m_dockManager)
                {
                    auto const main = window->m_dockManager->Current().MainWindow();
                    auto& settings = native::AppSettings::Current();
                    if (main && main->pinned != settings.AlwaysOnTop()) { settings.AlwaysOnTop(main->pinned); }
                }
            };
            options.mainWindowClosing = [weak]()
            {
                if (auto const window = weak.get()) { window->FinishDocking(); }
            };
            options.reportError = [](std::wstring const& error) noexcept { MIDIAPP_LOG_WARNING(error.c_str()); };

            docking::ui::PaneSpec pages{};
            pages.id = native::ExplorerPaneId;
            pages.title = options.appName;
            pages.canClose = false;
            pages.headerless = true;
            pages.create = [viewport]()
            {
                midiapp::DetachFromParent(viewport);
                controls::Grid::SetRow(viewport, 0);
                return viewport;
            };

            docking::ui::PaneSpec builder{};
            builder.id = native::BuilderPaneId;
            builder.title = std::wstring{ res::GetString(L"CiBuilderPaneName") };
            builder.defaultPlace = native::PlaceBuilder;
            builder.create = [weak]()
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
                auto const content = window->ProfileBuilderContent();
                midiapp::DetachFromParent(content);
                xaml::Automation::AutomationProperties::SetAutomationId(content, native::BuilderPaneId);
                return content;
            };
            options.floatingWindowNames.push_back({ { builder.id }, builder.title });

            KeepMainPlacement(initial, *this, m_chrome.WindowHandle());
            m_dockManager = std::make_shared<docking::ui::DockManager>(std::move(options));
            m_dockManager->RegisterPane(std::move(pages));
            m_dockManager->RegisterPane(std::move(builder));
            InitialContent().Visibility(xaml::Visibility::Collapsed);
            try
            {
                m_dockManager->Start(std::move(initial));
            }
            catch (...)
            {
                if (!restoring) { throw; }
                MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the saved Explorer layout. Showing the pages alone.");
                m_layoutStore.reset();
                auto fallback = native::DefaultExplorerLayout();
                KeepMainPlacement(fallback, *this, m_chrome.WindowHandle());
                m_dockManager->Start(std::move(fallback));
            }
            UpdateWindowTitle();
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to start docking. Keeping the Explorer pages in the main window.");
            try
            {
                auto const extras = TitleExtras();
                auto const viewport = ExplorerViewport();
                midiapp::DetachFromParent(extras);
                midiapp::DetachFromParent(viewport);
                m_dockManager.reset();
                m_layoutStore.reset();
                controls::Grid::SetRow(viewport, 1);
                InitialContent().Children().Append(extras);
                InitialContent().Children().Append(viewport);
                InitialContent().Visibility(xaml::Visibility::Visible);
                CiBuilderButton().IsEnabled(false);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to put the Explorer pages back.")
        }
    }

    _Use_decl_annotations_
    void MainWindow::SetExplorerTitle(winrt::hstring const& title)
    {
        if (m_dockManager && !m_closing)
        {
            auto const name = std::wstring{ title };
            m_dockManager->SetMainTitle(name, name);
        }
        else
        {
            Title(title);
        }
    }

    void MainWindow::OpenProfileBuilder() noexcept
    {
        try
        {
            if (m_closing) { return; }
            THROW_HR_IF(E_FAIL, !m_dockManager || !m_dockManager->OpenPane(native::BuilderPaneId));
            RefreshProfileBuilder();
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the Profile Builder.");
            try
            {
                ShowMessageAsync(res::GetString(L"CiBuilderPaneName"), res::GetString(L"CiBuilderPaneFailed"));
            }
            CATCH_LOG();
        }
    }

    _Use_decl_annotations_
    std::function<void()> MainWindow::AttachHostAppearance(docking::ui::HostAppearanceTarget const& target)
    {
        if (target.isMain) { return {}; }

        auto chrome = std::make_shared<midiapp::WindowChrome>();
        controls::Border fill{};
        controls::Border tint{};
        xaml::Data::Binding binding{};
        binding.Source(WindowFill());
        binding.Path(xaml::PropertyPath{ L"Background" });
        binding.Mode(xaml::Data::BindingMode::OneWay);
        fill.SetBinding(controls::Border::BackgroundProperty(), binding);

        controls::Grid layers{};
        layers.Children().Append(fill);
        layers.Children().Append(tint);
        midiapp::WindowChromeElements elements{};
        elements.Window = target.window;
        elements.Root = target.root;
        elements.Fill = fill;
        elements.Tint = tint;
        winrt::check_hresult(chrome->InitializeAppearance(elements, native::AppSettings::Current()));
        chrome->SetWindowIconFromResource(IDI_APPICON);
        midiapp::ColorDialogs(target.root);
        target.root.ActualThemeChanged([weak = std::weak_ptr{ chrome }](auto const& root, auto&&)
        {
            if (auto const host = weak.lock())
            {
                host->ApplyBackdrop();
                midiapp::ColorDialogs(root);
            }
        });

        std::function<void()> cleanup = [chrome, layers]() noexcept
        {
            chrome->Shutdown();
            try { midiapp::DetachFromParent(layers); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to remove the floating window's backdrop.")
        };
        target.backdropLayer.Children().Append(layers);
        m_floatingChrome = chrome;
        return cleanup;
    }

    void MainWindow::SaveLayout() noexcept
    {
        try
        {
            if (m_layoutStore && m_dockManager)
            {
                auto layout = m_dockManager->Snapshot();
                layout.SetPlacement(layout.MainWindow()->id, {});
                if (!m_layoutStore->SaveLast(layout))
                {
                    MIDIAPP_LOG_WARNING(L"Unable to save the Explorer layout.");
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the Explorer layout.")
    }

    void MainWindow::FinishDocking() noexcept
    {
        if (std::exchange(m_closing, true)) { return; }
        m_chrome.SavePlacement();
        SaveLayout();
        try
        {
            if (m_dockManager)
            {
                m_dockManager->ReleaseWhenIdle([weak = get_weak()]() noexcept
                {
                    if (auto const window = weak.get()) { window->ReleaseDocking(); }
                });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the Explorer panes.")
    }
}
