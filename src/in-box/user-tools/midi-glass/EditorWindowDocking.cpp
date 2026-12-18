// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The editor's panes in the docking library's windows: Add and Outline on the left, the page in
// the middle with what it sent under it, and the inspector on the right. Each pane can be moved,
// tabbed with others, or torn off into a window of its own, and the arrangement is kept for the
// next editor in the app's own folder.

#include "pch.h"

#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

#include "EditorWindow.xaml.h"

#include "AppSettings.h"
#include "StringResources.h"
#include "SyncDialogs.h"
#include "DockManager.h"
#include "HostAppearance.h"

// The docking library's store of pane arrangements, not document\LayoutStore.h, which keeps the
// customer's MIDI layouts.
#include "../model/LayoutStore.h"

#include <filesystem>

namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    namespace
    {
        // A torn-off pane's first window. The library's 520x380 leaves the page little room.
        constexpr int FloatingPaneWidth = 800;
        constexpr int FloatingPaneHeight = 560;

        // The app's own folder, beside its keyboard shortcuts. Not "Layouts": that's what the
        // customer's own MIDI layouts are called.
        constexpr wchar_t PaneLayoutsFolder[] = L"Pane layouts";

        HWND WindowHandle(_In_ xaml::Window const& window)
        {
            HWND hwnd{ nullptr };

            if (auto const native = window.try_as<::IWindowNative>())
            {
                winrt::check_hresult(native->get_WindowHandle(&hwnd));
            }

            THROW_HR_IF_NULL(E_HANDLE, hwnd);
            return hwnd;
        }

        // Where the window is now, the way the docking library measures its own windows. The
        // editor's place comes from its own setting, so the layout is given that place rather
        // than one of its own.
        docking::Placement MeasurePlacement(_In_ HWND hwnd)
        {
            docking::Placement placement{};
            WINDOWPLACEMENT native{};
            native.length = sizeof(native);
            THROW_IF_WIN32_BOOL_FALSE(::GetWindowPlacement(hwnd, &native));

            placement.maximized = native.showCmd == SW_SHOWMAXIMIZED ||
                (native.showCmd == SW_SHOWMINIMIZED && (native.flags & WPF_RESTORETOMAXIMIZED) != 0);

            RECT bounds{};

            if (::IsZoomed(hwnd) || ::IsIconic(hwnd))
            {
                // The normal position is in work area coordinates; move it to the screen's.
                bounds = native.rcNormalPosition;
                MONITORINFO work{};
                work.cbSize = sizeof(work);
                THROW_IF_WIN32_BOOL_FALSE(::GetMonitorInfoW(::MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &work));
                ::OffsetRect(&bounds, work.rcWork.left - work.rcMonitor.left, work.rcWork.top - work.rcMonitor.top);
            }
            else
            {
                THROW_IF_WIN32_BOOL_FALSE(::GetWindowRect(hwnd, &bounds));
            }

            placement.bounds = docking::Rect{ bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top };

            MONITORINFOEXW monitor{};
            monitor.cbSize = sizeof(monitor);
            THROW_IF_WIN32_BOOL_FALSE(::GetMonitorInfoW(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor));

            placement.monitor = monitor.szDevice;
            placement.monitorRect = docking::Rect{ monitor.rcMonitor.left, monitor.rcMonitor.top,
                monitor.rcMonitor.right - monitor.rcMonitor.left, monitor.rcMonitor.bottom - monitor.rcMonitor.top };

            if (auto const dpi = ::GetDpiForWindow(hwnd); dpi != 0)
            {
                placement.dpi = dpi;
            }

            return placement;
        }

        void GiveMainPlace(_Inout_ docking::Layout& layout, _In_ xaml::Window const& window)
        {
            if (auto const* main = layout.MainWindow())
            {
                layout.SetPlacement(main->id, MeasurePlacement(WindowHandle(window)));
            }
        }

        std::wstring PaneTitle(_In_ std::wstring const& paneId)
        {
            wchar_t const* key = L"PanePageTitle";

            if (paneId == ::midiglass::AddPaneId) { key = L"PaneAddTitle"; }
            else if (paneId == ::midiglass::OutlinePaneId) { key = L"PaneOutlineTitle"; }
            else if (paneId == ::midiglass::InspectorPaneId) { key = L"PaneInspectorTitle"; }
            else if (paneId == ::midiglass::MonitorPaneId) { key = L"PaneMonitorTitle"; }
            else if (paneId == ::midiglass::LayoutSettingsPaneId) { key = L"PaneLayoutSettingsTitle"; }
            else if (paneId == ::midiglass::SequencePaneId) { key = L"PaneSequenceTitle"; }
            else if (paneId == ::midiglass::ScriptPaneId) { key = L"PaneScriptTitle"; }

            return std::wstring{ resources::GetString(key) };
        }

        // What holds an element. The element's own Parent first: once its holder is out of the
        // window, the visual tree no longer says, but the holder still won't let it go.
        xaml::DependencyObject HolderOf(_In_ xaml::UIElement const& element)
        {
            if (auto const framework = element.try_as<xaml::FrameworkElement>())
            {
                if (auto parent = framework.Parent())
                {
                    return parent;
                }
            }

            return media::VisualTreeHelper::GetParent(element);
        }

        // Takes an element out of whatever holds it, so it can go somewhere else: an element can
        // only have one parent.
        void Detach(_In_ xaml::UIElement const& element)
        {
            auto const parent = HolderOf(element);

            if (auto const panel = parent.try_as<controls::Panel>())
            {
                uint32_t index{};

                if (panel.Children().IndexOf(element, index))
                {
                    panel.Children().RemoveAt(index);
                }
            }
            else if (auto const border = parent.try_as<controls::Border>())
            {
                border.Child(nullptr);
            }
            else if (auto const presenter = parent.try_as<controls::ContentPresenter>())
            {
                presenter.Content(nullptr);
            }
            else if (auto const content = parent.try_as<controls::ContentControl>())
            {
                content.Content(nullptr);
            }

            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, HolderOf(element) != nullptr);
        }
    }

    docking::Layout EditorWindow::DefaultLayout() const
    {
        auto const& settings = ::midiglass::AppSettings::Current();

        // The sizes the panes had before they could move, so the editor opens the way it was left.
        ::midiglass::GlassPaneSizes sizes{};
        sizes.LeftWidth = settings.EditorLeftPaneWidth();
        sizes.InspectorWidth = settings.EditorInspectorWidth();
        sizes.MonitorHeight = settings.EditorMonitorHeight();

        int32_t width{ 0 };
        int32_t height{ 0 };

        if (auto const content = Content().try_as<xaml::FrameworkElement>())
        {
            width = static_cast<int32_t>(content.ActualWidth());
            height = static_cast<int32_t>(content.ActualHeight());
        }

        return ::midiglass::MakeDefaultGlassLayout(width, height, sizes);
    }

    void EditorWindow::StartDocking() noexcept
    {
        auto const owner = get_strong();

        try
        {
            if (m_closing || m_dockManager != nullptr)
            {
                return;
            }

            std::wstring executable(32768, L'\0');
            auto const length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
            THROW_LAST_ERROR_IF(length == 0);
            THROW_HR_IF(HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), length >= executable.size());
            executable.resize(length);

            auto const userFolder = ::midiglass::devicesync::DataFile(PaneLayoutsFolder);
            THROW_HR_IF(E_FAIL, userFolder.empty());

            // Never the MIDI configuration.
            auto const stock = std::filesystem::path{ executable }.parent_path() / L"Assets" / L"Pane layouts";
            auto store = std::make_shared<docking::LayoutStore>(stock, std::filesystem::path{ userFolder });

            auto const fallback = DefaultLayout();
            auto initial = fallback;
            auto fromFile = false;
            auto const last = store->ReadLast();

            if (last.status == docking::LastLayoutStatus::Loaded && last.layout.has_value())
            {
                initial = *last.layout;
                fromFile = true;

                for (auto const& pane : ::midiglass::RestoreRequiredGlassPanes(initial))
                {
                    MIDIAPP_LOG_INFO_WITH_DETAIL(L"Put a pane back in the saved layout.", pane.c_str());
                }
            }
            else if (last.status != docking::LastLayoutStatus::Missing)
            {
                // A file this version can't read is left alone, for the version that wrote it.
                MIDIAPP_LOG_WARNING(std::format(L"Unable to use the saved pane layout ({}): {}. It won't be saved over this time.",
                    static_cast<int>(last.status), last.error).c_str());
            }

            m_layoutStore = std::move(store);
            m_saveLastLayout = last.status == docking::LastLayoutStatus::Missing ||
                last.status == docking::LastLayoutStatus::Loaded;

            GiveMainPlace(initial, *this);

            docking::ui::DockOptions options{};
            options.appName = std::wstring{ resources::GetString(L"AppDisplayName") };
            options.mainWindow = *this;
            options.mainContentHost = ShellContentHost();
            options.floatWidth = FloatingPaneWidth;
            options.floatHeight = FloatingPaneHeight;
            options.fillSingleFloatingTab = true;
            options.commands = &m_commands;
            options.defaultLayout = [fallback]() { return fallback; };

            options.attachHostAppearance = [weak = get_weak()](docking::ui::HostAppearanceTarget const& target)
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr);
                    return window->AttachHostAppearance(target);
                };

            // The menus move up into the title bar, beside the window's name, with Undo and Redo
            // after them. The buttons are the ones in EditorWindow.xaml, so RefreshCommandText
            // still dims them.
            options.mainTitleContent = [weak = get_weak()]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);

                    auto const bar = window->m_menuBar;
                    THROW_HR_IF_NULL(E_UNEXPECTED, bar);

                    if (window->MenuBarHost().Child() == bar)
                    {
                        window->MenuBarHost().Child(nullptr);
                    }

                    window->MenuBarHost().Visibility(xaml::Visibility::Collapsed);

                    // Asked again when the title bar is made again: they may still be in the last one.
                    Detach(bar);

                    auto const history = window->TitleHistoryButtons();
                    Detach(history);

                    // As tall as the menu items, which stop 1 epx above the title bar's bottom border.
                    history.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
                    history.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                    history.Visibility(xaml::Visibility::Visible);

                    controls::StackPanel content{};
                    content.Orientation(controls::Orientation::Horizontal);
                    content.Spacing(4);
                    content.Children().Append(bar);
                    content.Children().Append(history);

                    return content;
                };

            // The app's appearance button stays at the right end of the title bar.
            options.mainTitleTrailingContent = [weak = get_weak()]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);

                    auto const button = window->AppearanceButton();
                    Detach(button);
                    return button;
                };

            options.mainTitleNamePlate = true;

            options.mainWindowClosing = [weak = get_weak()]() noexcept
                {
                    try
                    {
                        if (auto const window = weak.get())
                        {
                            window->SaveLayout(true);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to save the pane layout as the window closed.")
                };

            options.layoutChanged = [weak = get_weak()]() noexcept
                {
                    if (auto const window = weak.get())
                    {
                        window->OnLayoutChanged();
                    }
                };

            options.routeShortcut = [weak = get_weak()](docking::ShortcutKeyEvent const& event) noexcept
                {
                    if (auto const window = weak.get())
                    {
                        return window->RouteDockedKey(event);
                    }

                    return docking::ShortcutRoute::FocusedControl;
                };

            options.reportError = [](std::wstring const& error) noexcept
                {
                    MIDIAPP_LOG_WARNING(error.c_str());
                };

            ShellContentHost().Visibility(xaml::Visibility::Visible);
            AppTitleBar().Visibility(xaml::Visibility::Collapsed);
            ContentRoot().Visibility(xaml::Visibility::Collapsed);

            // Some panes sit inside others in the XAML: the monitor is inside the page. Once its
            // holder leaves the window, an element no longer says what holds it, so every pane
            // comes out of the page while the page is still in the window, the inner ones first.
            for (auto const paneId : { ::midiglass::MonitorPaneId, ::midiglass::LayoutSettingsPaneId, ::midiglass::InspectorPaneId,
                                       ::midiglass::OutlinePaneId, ::midiglass::AddPaneId, ::midiglass::PagePaneId })
            {
                TakePaneContent(paneId);
            }

            m_dockManager = std::make_shared<docking::ui::DockManager>(std::move(options));
            RegisterDockedPanes();

            try
            {
                m_dockManager->Start(std::move(initial));
            }
            catch (...)
            {
                // The one cause under the app's control is a saved arrangement that can't be shown
                // (a torn-off window that can't be made, say). The window opens as a new install's
                // would instead, and that arrangement replaces the saved one.
                if (!fromFile)
                {
                    throw;
                }

                MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the saved pane layout. Using the standard one.");
                m_dockManager->Start(fallback);
            }

            // The manager starts with the app's name in the title bar.
            UpdateTitle();

            // A sequence pane kept from last time has nothing to show until a sequence is picked.
            if (IsDockedPaneOpen(::midiglass::SequencePaneId))
            {
                CloseDockedPane(::midiglass::SequencePaneId);
            }
        }
        catch (...)
        {
            // Every part of the editor lives in a pane. Without them there's no editor to show, so
            // the app stops here rather than leave a window that can't be used.
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to dock the editor's panes.");
            FAIL_FAST_CAUGHT_EXCEPTION_MSG("Unable to dock the layout editor's panes.");
        }
    }

    void EditorWindow::RegisterDockedPanes()
    {
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || manager == nullptr);

        auto ids = ::midiglass::GlassPaneIds();

        for (auto const& id : ::midiglass::GlassEditorPaneIds())
        {
            ids.push_back(id);
        }

        for (auto const& id : ids)
        {
            docking::ui::PaneSpec pane{};
            pane.id = id;
            pane.title = PaneTitle(id);
            pane.canClose = id != ::midiglass::PagePaneId;

            // The page is the window's main content, so it has no tab while it's on its own.
            pane.headerless = id == ::midiglass::PagePaneId;
            pane.defaultPlace = ::midiglass::PlaceGlassPane;

            // Where a closed pane was doesn't keep its size, so the monitor would come back as half
            // the page. It goes back under the page at its own height instead.
            pane.preferDefaultPlace = id == ::midiglass::MonitorPaneId;
            pane.create = [weak = get_weak(), id]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);
                    return window->TakePaneContent(id);
                };

            manager->RegisterPane(std::move(pane));
        }
    }

    _Use_decl_annotations_
    xaml::FrameworkElement EditorWindow::TakePaneContent(std::wstring const& paneId)
    {
        xaml::FrameworkElement content{ nullptr };

        if (paneId == ::midiglass::AddPaneId) { content = PalettePane(); }
        else if (paneId == ::midiglass::OutlinePaneId) { content = OutlinePane(); }
        else if (paneId == ::midiglass::PagePaneId) { content = PagePanePanel(); }
        else if (paneId == ::midiglass::InspectorPaneId) { content = InspectorPanePanel(); }
        else if (paneId == ::midiglass::MonitorPaneId) { content = MonitorPanePanel(); }
        else if (paneId == ::midiglass::LayoutSettingsPaneId) { content = LayoutSettingsPanel(); }
        else if (paneId == ::midiglass::SequencePaneId) { content = SequencePaneContent(); }
        else if (paneId == ::midiglass::ScriptPaneId) { content = MakeScriptPane(); }

        THROW_HR_IF_NULL(E_INVALIDARG, content);

        Detach(content);

        controls::Grid::SetRow(content, 0);
        controls::Grid::SetRowSpan(content, 1);
        controls::Grid::SetColumn(content, 0);
        controls::Grid::SetColumnSpan(content, 1);
        content.Width(std::numeric_limits<double>::quiet_NaN());
        content.Visibility(xaml::Visibility::Visible);
        xaml::Automation::AutomationProperties::SetAutomationId(content, winrt::hstring{ paneId });

        return content;
    }

    _Use_decl_annotations_
    void EditorWindow::ShowDockedPane(std::wstring const& paneId) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();

            if (manager == nullptr || m_closing)
            {
                return;
            }

            if (manager->Current().Contains(paneId))
            {
                manager->ActivatePane(paneId);
            }
            else
            {
                manager->OpenPane(paneId);
            }

            if (!m_closing && manager == m_dockManager.get())
            {
                QueueLayoutSave();

                if (m_refreshMenuBar)
                {
                    m_refreshMenuBar();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a pane.")
    }

    _Use_decl_annotations_
    void EditorWindow::CloseDockedPane(std::wstring const& paneId) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();

            if (manager == nullptr || m_closing || !manager->Current().Contains(paneId))
            {
                return;
            }

            manager->ClosePane(paneId);

            if (!m_closing && manager == m_dockManager.get())
            {
                QueueLayoutSave();

                if (m_refreshMenuBar)
                {
                    m_refreshMenuBar();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close a pane.")
    }

    _Use_decl_annotations_
    bool EditorWindow::IsDockedPaneOpen(std::wstring const& paneId) const noexcept
    {
        try
        {
            return m_dockManager != nullptr && !m_closing && m_dockManager->Current().Contains(paneId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell whether a pane is open.")

        return false;
    }

    _Use_decl_annotations_
    void EditorWindow::TogglePane(std::wstring const& paneId) noexcept
    {
        try
        {
            if (m_dockManager == nullptr || m_closing)
            {
                return;
            }

            if (IsDockedPaneOpen(paneId))
            {
                CloseDockedPane(paneId);
            }
            else
            {
                ShowDockedPane(paneId);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide a pane.")
    }

    void EditorWindow::ResetLayout() noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();

            if (manager == nullptr || m_closing)
            {
                return;
            }

            // The window stays where it is; only the panes go back.
            auto layout = DefaultLayout();
            GiveMainPlace(layout, *this);

            for (auto const& warning : manager->ApplyLayout(std::move(layout)))
            {
                MIDIAPP_LOG_WARNING(warning.c_str());
            }

            // ApplyLayout doesn't count as the customer's change, so it isn't reported back.
            if (!m_closing && manager == m_dockManager.get())
            {
                OnLayoutChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put the panes back where they started.")
    }

    void EditorWindow::OnLayoutChanged() noexcept
    {
        try
        {
            if (m_dockManager == nullptr || m_closing)
            {
                return;
            }

            // Saved after the library has finished the change, not from inside it.
            QueueLayoutSave();

            // The layout settings tab closed by its own close button: the page catches up with
            // anything changed there, the way the settings' Done button does it. On its own turn,
            // since it rebuilds the page.
            if (m_layoutSettingsShowing && !IsDockedPaneOpen(::midiglass::LayoutSettingsPaneId) && m_dispatcher != nullptr)
            {
                m_dispatcher.TryEnqueue([weak = get_weak()]()
                    {
                        if (auto const window = weak.get(); window != nullptr && !window->m_closing &&
                            window->m_layoutSettingsShowing && !window->IsDockedPaneOpen(::midiglass::LayoutSettingsPaneId))
                        {
                            window->ShowLayoutSettings(false);
                        }
                    });
            }

            // The layout settings tab opened some other way than the editor's own commands (the
            // Window menu, say, or putting the panes back): fill it in, the way opening it does.
            if (!m_layoutSettingsShowing && IsDockedPaneOpen(::midiglass::LayoutSettingsPaneId) && m_dispatcher != nullptr)
            {
                m_dispatcher.TryEnqueue([weak = get_weak()]()
                    {
                        if (auto const window = weak.get(); window != nullptr && !window->m_closing &&
                            !window->m_layoutSettingsShowing && window->IsDockedPaneOpen(::midiglass::LayoutSettingsPaneId))
                        {
                            window->ShowLayoutSettings(true);
                        }
                    });
            }

            // The sequence pane closed: any test of it stops, and its edits are already in.
            if (m_sequenceWorking != nullptr && !IsDockedPaneOpen(::midiglass::SequencePaneId))
            {
                StopSequenceTest();
                m_sequenceWorking = nullptr;
                m_sequencePaneName.clear();
            }

            if (m_refreshMenuBar)
            {
                m_refreshMenuBar();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to follow a change to the panes.")
    }

    void EditorWindow::QueueLayoutSave() noexcept
    {
        try
        {
            if (m_layoutSaveQueued || m_layoutFinalized || !m_saveLastLayout || m_closing)
            {
                return;
            }

            if (auto const queue = DispatcherQueue())
            {
                m_layoutSaveQueued = queue.TryEnqueue([weak = get_weak()]() noexcept
                    {
                        try
                        {
                            if (auto const window = weak.get())
                            {
                                window->m_layoutSaveQueued = false;

                                if (!window->m_closing)
                                {
                                    window->SaveLayout(false);
                                }
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to save the pane layout.")
                    });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to queue a save of the pane layout.")
    }

    _Use_decl_annotations_
    void EditorWindow::SaveLayout(bool final) noexcept
    {
        try
        {
            auto const owner = get_strong();

            if (m_dockManager == nullptr || m_layoutStore == nullptr || m_layoutFinalized)
            {
                return;
            }

            if (final)
            {
                m_layoutFinalized = true;
            }

            if (!m_saveLastLayout)
            {
                return;
            }

            auto layout = m_dockManager->Snapshot();

            // The editor keeps its own place (EditorPlacement), so a second editor still cascades.
            if (auto const* main = layout.MainWindow())
            {
                layout.SetPlacement(main->id, docking::Placement{});
            }

            if (!m_layoutStore->SaveLast(layout))
            {
                MIDIAPP_LOG_WARNING(L"Unable to save the pane layout.");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the pane layout.")
    }

    void EditorWindow::FinishDocking() noexcept
    {
        try
        {
            auto const manager = m_dockManager.get();

            if (manager == nullptr)
            {
                return;
            }

            SaveLayout(true);

            // The library may still be closing its windows; it lets go once it's done.
            std::function<void()> done = [weak = get_weak(), manager]() noexcept
                {
                    if (auto const window = weak.get(); window != nullptr && window->m_dockManager.get() == manager)
                    {
                        window->m_hostRoots.clear();
                        window->m_dockManager.reset();
                    }
                };

            manager->ReleaseWhenIdle(std::move(done));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to let go of the editor's panes.")
    }

    void EditorWindow::CloseEditor() noexcept
    {
        try
        {
            auto const owner = get_strong();

            if (auto const manager = m_dockManager.get(); manager != nullptr && !m_closing)
            {
                // Through the library, so its windows save and close with this one. The layout is
                // saved as it closes (mainWindowClosing), not here, in case closing is called off.
                manager->CloseMain();
                return;
            }

            Close();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the editor.")
    }

    void EditorWindow::UpdateTitle() noexcept
    {
        try
        {
            auto const title = resources::FormatString(L"EditorWindowTitleFormat", m_editor.Document().Name);

            Title(title);
            AppTitleTextBlock().Text(title);

            if (m_dockManager != nullptr && !m_closing)
            {
                m_dockManager->SetMainTitle(std::wstring{ title }, std::wstring{ title });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set the window title.")
    }

    xaml::XamlRoot EditorWindow::AskingRoot() noexcept
    {
        try
        {
            auto const main = Content().XamlRoot();
            auto const foreground = ::GetForegroundWindow();

            if (m_closing || foreground == nullptr)
            {
                return main;
            }

            for (auto const& [id, weak] : m_hostRoots)
            {
                auto const root = weak.get();

                if (root == nullptr || root.XamlRoot() == nullptr || root.XamlRoot() == main)
                {
                    continue;
                }

                auto const xamlRoot = root.XamlRoot();

                if (winrt::Microsoft::UI::GetWindowFromWindowId(xamlRoot.ContentIslandEnvironment().AppWindowId()) == foreground)
                {
                    return xamlRoot;
                }
            }

            return main;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find where to show a dialog.")

        return Content().XamlRoot();
    }

    _Use_decl_annotations_
    void EditorWindow::ShowOnAskingRoot(controls::ContentDialog const& dialog)
    {
        auto const root = AskingRoot();
        dialog.XamlRoot(root);

        // A torn-off window has its own theme, which the dialog takes instead of the editor's.
        if (root != nullptr && root != Content().XamlRoot())
        {
            if (auto const content = root.Content().try_as<xaml::FrameworkElement>())
            {
                dialog.RequestedTheme(content.ActualTheme());
            }
        }
    }

    _Use_decl_annotations_
    docking::ShortcutRoute EditorWindow::RouteDockedKey(docking::ShortcutKeyEvent const& event) noexcept
    {
        try
        {
            if (m_closing)
            {
                return docking::ShortcutRoute::FocusedControl;
            }

            // Anything the customer might be typing in keeps its keys.
            auto textFocused = false;

            if (auto const found = m_hostRoots.find(event.window); found != m_hostRoots.end())
            {
                if (auto const root = found->second.get(); root != nullptr && root.XamlRoot() != nullptr)
                {
                    auto const focused = xaml::Input::FocusManager::GetFocusedElement(root.XamlRoot());

                    textFocused = focused.try_as<controls::TextBox>() != nullptr ||
                        focused.try_as<controls::NumberBox>() != nullptr ||
                        focused.try_as<controls::AutoSuggestBox>() != nullptr ||
                        focused.try_as<controls::RichEditBox>() != nullptr ||
                        focused.try_as<controls::PasswordBox>() != nullptr;
                }
            }

            switch (::midiglass::RouteGlassKey(event, textFocused))
            {
            case ::midiglass::GlassKeyRoute::Commands:
                return docking::ShortcutRoute::Registry;

            case ::midiglass::GlassKeyRoute::CommandsWithoutPane:
            {
                // Without the pane's scope, so the keys that work on the page's controls stay
                // with the text box.
                auto const result = m_commands.HandleKey(commandkit::KeyChord{ event.key, event.modifiers }, {});

                return result != commandkit::KeyResult::NotHandled
                    ? docking::ShortcutRoute::Handled
                    : docking::ShortcutRoute::FocusedControl;
            }

            default:
                return docking::ShortcutRoute::FocusedControl;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to route a key.")

        return docking::ShortcutRoute::FocusedControl;
    }
}
