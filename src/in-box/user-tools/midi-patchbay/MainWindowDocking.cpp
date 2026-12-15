// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The patch window's panes in the docking library's windows: Steps and Endpoints on the left, the
// patch in the middle, and the details and the memories and tags on the right. Each pane can be
// moved, tabbed with others, or torn off into a window of its own, and the arrangement is kept for
// the next window in the app's own folder.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"
#include "DockManager.h"
#include "LayoutStore.h"
#include "HostAppearance.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // A torn-off pane's first window. The library's 520x380 leaves the patch little room.
        constexpr int FloatingPaneWidth = 800;
        constexpr int FloatingPaneHeight = 560;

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
        // editor's place comes from its own setting (and the cascade of new windows), so the
        // layout is given that place rather than one of its own.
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
                auto const id = main->id;
                layout.SetPlacement(id, MeasurePlacement(WindowHandle(window)));
                layout.SetPinned(id, patchbay::AppSettings::Current().AlwaysOnTop());
            }
        }

        std::wstring PaneTitle(_In_ std::wstring const& paneId)
        {
            wchar_t const* key = L"PanePatchTitle";

            if (paneId == patchbay::StepsPaneId) { key = L"PaneStepsTitle"; }
            else if (paneId == patchbay::EndpointsPaneId) { key = L"PaneEndpointsTitle"; }
            else if (paneId == patchbay::InspectorPaneId) { key = L"InspectorPaneTitle"; }
            else if (paneId == patchbay::MemoriesPaneId) { key = L"PaneMemoriesTitle"; }
            else if (paneId == patchbay::StepEditorPaneId) { key = L"StepEditorPaneTitle"; }
            else if (paneId == patchbay::TracePaneId) { key = L"PaneTraceTitle"; }
            else if (paneId == patchbay::ScriptPaneId) { key = L"PaneScriptTitle"; }

            return std::wstring{ resources::GetString(key) };
        }

        // Takes an element out of whatever holds it, so it can go somewhere else: an element can
        // only have one parent.
        void Detach(_In_ xaml::UIElement const& element)
        {
            auto const parent = media::VisualTreeHelper::GetParent(element);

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

            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, media::VisualTreeHelper::GetParent(element) != nullptr);
        }
    }

    bool MainWindow::StartDocking() noexcept
    {
        auto const owner = get_strong();

        try
        {
            if (m_closing || m_dockManager != nullptr)
            {
                return false;
            }

            wil::unique_cotaskmem_string local{};
            THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));

            std::wstring executable(32768, L'\0');
            auto const length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
            THROW_LAST_ERROR_IF(length == 0);
            THROW_HR_IF(HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), length >= executable.size());
            executable.resize(length);

            // The app's own folder, beside its keyboard shortcuts. Never the MIDI configuration.
            auto const stock = std::filesystem::path{ executable }.parent_path() / L"Assets" / L"Layouts";
            auto const user = std::filesystem::path{ local.get() } / L"Microsoft" / L"Windows MIDI Patchbay" / L"Layouts";
            auto store = std::make_shared<docking::LayoutStore>(stock, user);

            auto const fallback = DefaultLayout();
            auto initial = fallback;
            auto const last = store->ReadLast();

            if (last.status == docking::LastLayoutStatus::Loaded && last.layout.has_value())
            {
                initial = *last.layout;

                for (auto const& pane : patchbay::RestoreRequiredPatchbayPanes(initial))
                {
                    MIDIAPP_LOG_INFO_WITH_DETAIL(L"Put a pane back in the saved layout.", pane.c_str());
                }

                // A new window has no step to edit yet.
                patchbay::CloseStepEditorPane(initial);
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

            // The menus move up into the title bar, beside the window's name.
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

                    // Asked again when the title bar is made again: it may still be in the last one.
                    Detach(bar);
                    return bar;
                };

            options.mainTitleTrailingContent = [weak = get_weak()]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);

                    auto const button = window->LibraryButton();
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

            auto const menuBar = MenuBarHost().Child();

            auto restore = wil::scope_exit([&]() noexcept
                {
                    try
                    {
                        m_dockManager.reset();

                        for (auto const& home : m_paneHomes)
                        {
                            home();
                        }

                        m_paneHomes.clear();
                        m_hostRoots.clear();

                        // The step settings go back into their dialog.
                        if (m_stepEditorInPane)
                        {
                            EndStepEditing();

                            auto const body = BlockDialogBody();
                            Detach(body);
                            body.Margin(xaml::ThicknessHelper::FromUniformLength(0));
                            BlockDialog().Content(body);
                            m_stepEditorInPane = false;
                        }

                        m_stepEditorPane = nullptr;
                        m_tracePane = nullptr;
                        m_tracePaneContent = nullptr;
                        m_tracePaneRun = nullptr;
                        m_tracePaneRunTrace = nullptr;
                        m_layoutStore.reset();
                        m_saveLastLayout = false;

                        if (menuBar != nullptr && MenuBarHost().Child() == nullptr)
                        {
                            Detach(menuBar);
                            MenuBarHost().Child(menuBar);
                        }

                        if (media::VisualTreeHelper::GetParent(LibraryButton()) == nullptr)
                        {
                            AppTitleBar().Children().Append(LibraryButton());
                        }

                        ShellContentHost().Visibility(xaml::Visibility::Collapsed);
                        AppTitleBar().Visibility(xaml::Visibility::Visible);
                        MenuBarHost().Visibility(xaml::Visibility::Visible);
                        ContentRoot().Visibility(xaml::Visibility::Visible);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to put the panes back after docking failed.")
                });

            ShellContentHost().Visibility(xaml::Visibility::Visible);
            AppTitleBar().Visibility(xaml::Visibility::Collapsed);
            ContentRoot().Visibility(xaml::Visibility::Collapsed);

            m_dockManager = std::make_shared<docking::ui::DockManager>(std::move(options));
            RegisterDockedPanes();
            m_dockManager->Start(std::move(initial));

            // The library's tabs close and move the side panes now.
            InspectorCloseButton().Visibility(xaml::Visibility::Collapsed);
            InspectorPopOutButton().Visibility(xaml::Visibility::Collapsed);
            LogicNamesCloseButton().Visibility(xaml::Visibility::Collapsed);

            restore.release();
            m_paneHomes.clear();
            return true;
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to dock the editor's panes. They stay in their fixed places.");
        }

        return false;
    }

    void MainWindow::RegisterDockedPanes()
    {
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || manager == nullptr);

        for (auto const& id : patchbay::PatchbayPaneIds())
        {
            docking::ui::PaneSpec pane{};
            pane.id = id;
            pane.title = PaneTitle(id);
            pane.canClose = id != patchbay::PatchPaneId;
            pane.defaultPlace = patchbay::PlacePatchbayPane;
            pane.create = [weak = get_weak(), id]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);
                    return window->TakePaneContent(id);
                };

            manager->RegisterPane(std::move(pane));
        }

        // The editors that used to be dialogs. Each is made once and kept, so its state lives in
        // this window rather than in whichever window shows it.
        for (auto const& id : patchbay::PatchbayEditorPaneIds())
        {
            docking::ui::PaneSpec pane{};
            pane.id = id;
            pane.title = PaneTitle(id);
            pane.canClose = true;
            pane.defaultPlace = patchbay::PlacePatchbayEditorPane;
            pane.create = [weak = get_weak(), id]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, window == nullptr || window->m_closing);

                    if (id == patchbay::StepEditorPaneId) { return window->MakeStepEditorPane(); }
                    if (id == patchbay::ScriptPaneId) { return window->MakeScriptPane(); }
                    return window->MakeTracePane();
                };

            if (id == patchbay::StepEditorPaneId)
            {
                // Unapplied settings are asked about before the editor closes.
                pane.mayClose = [weak = get_weak()](docking::PaneId const&, std::function<void(bool)> answer)
                    {
                        if (auto const window = weak.get())
                        {
                            window->AskStepEditorMayClose(std::move(answer));
                            return;
                        }

                        answer(true);
                    };
            }

            manager->RegisterPane(std::move(pane));
        }
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::TakePaneContent(std::wstring const& paneId)
    {
        xaml::FrameworkElement content{ nullptr };

        if (paneId == patchbay::StepsPaneId) { content = StepsPanel(); }
        else if (paneId == patchbay::EndpointsPaneId) { content = EndpointsPanel(); }
        else if (paneId == patchbay::PatchPaneId) { content = PatchPanePanel(); }
        else if (paneId == patchbay::InspectorPaneId) { content = InspectorPanel(); }
        else if (paneId == patchbay::MemoriesPaneId) { content = LogicNamesPanel(); }

        THROW_HR_IF_NULL(E_INVALIDARG, content);

        // Remember where MainWindow.xaml put it, in case docking fails part way through starting.
        if (auto const home = media::VisualTreeHelper::GetParent(content).try_as<controls::Panel>())
        {
            uint32_t index{};

            if (home.Children().IndexOf(content, index))
            {
                auto const row = controls::Grid::GetRow(content);
                auto const column = controls::Grid::GetColumn(content);
                auto const width = content.Width();
                auto const visibility = content.Visibility();

                m_paneHomes.push_back([weakHome = winrt::make_weak(home), weakContent = winrt::make_weak(content),
                    index, row, column, width, visibility]()
                    {
                        auto const panel = weakHome.get();
                        auto const element = weakContent.get();

                        if (panel == nullptr || element == nullptr)
                        {
                            return;
                        }

                        Detach(element);
                        controls::Grid::SetRow(element, row);
                        controls::Grid::SetColumn(element, column);
                        element.Width(width);
                        element.Visibility(visibility);
                        panel.Children().InsertAt((std::min)(index, panel.Children().Size()), element);
                    });
            }
        }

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
    void MainWindow::ShowDockedPane(std::wstring const& paneId) noexcept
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
    void MainWindow::CloseDockedPane(std::wstring const& paneId) noexcept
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
    bool MainWindow::IsDockedPaneOpen(std::wstring const& paneId) const noexcept
    {
        try
        {
            return m_dockManager != nullptr && !m_closing && m_dockManager->Current().Contains(paneId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell whether a pane is open.")

        return false;
    }

    _Use_decl_annotations_
    void MainWindow::TogglePane(std::wstring const& paneId) noexcept
    {
        try
        {
            if (m_dockManager == nullptr || m_closing)
            {
                return;
            }

            auto const open = IsDockedPaneOpen(paneId);

            if (paneId == patchbay::MemoriesPaneId)
            {
                // The list fills and empties with its pane.
                ShowLogicNames(!open);
            }
            else if (open)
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

    void MainWindow::ResetLayout() noexcept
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

    void MainWindow::OnLayoutChanged() noexcept
    {
        try
        {
            if (m_dockManager == nullptr || m_closing)
            {
                return;
            }

            // Saved after the library has finished the change, not from inside it.
            QueueLayoutSave();

            // The step editor was closed, by its tab or by putting the panes back. Whatever wasn't
            // applied is let go. A step editor opened with nothing to edit, by a layout undo say,
            // closes again.
            auto const stepEditorOpen = IsDockedPaneOpen(patchbay::StepEditorPaneId);

            if (!m_editingBlockId.empty() && m_stepEditorInPane && !stepEditorOpen)
            {
                EndStepEditing();
            }
            else if (m_editingBlockId.empty() && stepEditorOpen)
            {
                CloseStepEditor();
            }

            RefreshTracePane(false);

            // The memories and tags list fills only while its pane is open.
            if (auto const open = IsDockedPaneOpen(patchbay::MemoriesPaneId); open != m_showingLogicNames && !m_syncingPanes)
            {
                m_syncingPanes = true;
                auto const resetSyncing = wil::scope_exit([this]() noexcept { m_syncingPanes = false; });
                ShowLogicNames(open);
            }

            if (m_refreshMenuBar)
            {
                m_refreshMenuBar();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to follow a change to the panes.")
    }

    void MainWindow::QueueLayoutSave() noexcept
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
    void MainWindow::SaveLayout(bool final) noexcept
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

            // Without its step, the editor would open empty in the next window.
            patchbay::CloseStepEditorPane(layout);

            // The editor keeps its own place (EditorPlacement), so new windows still cascade.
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

    void MainWindow::FinishDocking() noexcept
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

    void MainWindow::CloseEditor() noexcept
    {
        try
        {
            auto const owner = get_strong();

            if (auto const manager = m_dockManager.get(); manager != nullptr && !m_closing)
            {
                // Through the library, so its windows save and close with this one. The layout is saved
                // as it closes (mainWindowClosing), not here, in case closing is called off.
                manager->CloseMain();
                return;
            }

            Close();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the editor.")
    }

    _Use_decl_annotations_
    docking::ShortcutRoute MainWindow::RouteDockedKey(docking::ShortcutKeyEvent const& event) noexcept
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

            return patchbay::RoutePatchbayKey(event, textFocused);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to route a key.")

        return docking::ShortcutRoute::FocusedControl;
    }

    docking::Layout MainWindow::DefaultLayout()
    {
        auto const& settings = patchbay::AppSettings::Current();
        auto const width = RootGrid().ActualWidth();

        return patchbay::MakeDefaultPatchbayLayout(settings.EditorPaletteWidth(), settings.EditorInspectorWidth(),
            width > 0 ? static_cast<int32_t>(width) : 0);
    }
}
