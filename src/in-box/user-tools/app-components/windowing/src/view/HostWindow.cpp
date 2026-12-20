// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// One top-level window the manager owns. See HostWindow.h.

#include "pch.h"
#include "HostWindow.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockTrace.h"

#include <utility>
#include <winrt/Microsoft.UI.Xaml.Data.h>

namespace docking::ui
{
    namespace
    {
        BOOL CALLBACK AddMonitor(_In_ HMONITOR monitor, HDC, LPRECT, _In_ LPARAM data)
        {
            auto list = reinterpret_cast<std::vector<MonitorInfo>*>(data);
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);

            if (GetMonitorInfoW(monitor, &info))
            {
                UINT dpiX = 96;
                UINT dpiY = 96;
                GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
                MonitorInfo m;
                m.name = info.szDevice;
                m.rect = Rect{ info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top };
                m.work = Rect{ info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left, info.rcWork.bottom - info.rcWork.top };
                m.dpi = dpiX;
                m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
                list->push_back(std::move(m));
            }

            return TRUE;
        }

        uiwin::OverlappedPresenter Presenter(_In_ uiwin::AppWindow const& window)
        {
            return window.Presenter().try_as<uiwin::OverlappedPresenter>();
        }

        // The executable's first icon group, which is the icon Windows shows for the file. A
        // numbered resource comes back as "#n", which LoadImage reads the same way.
        BOOL CALLBACK FirstIconGroup(_In_ HMODULE, _In_ LPCWSTR, _In_ LPWSTR name, _In_ LONG_PTR data) noexcept
        {
            try
            {
                auto& found = *reinterpret_cast<std::wstring*>(data);
                found = IS_INTRESOURCE(name) ? std::format(L"#{}", reinterpret_cast<uintptr_t>(name)) : std::wstring{ name };
            }
            CATCH_LOG();

            return FALSE;
        }
    }

    std::vector<MonitorInfo> EnumerateMonitors()
    {
        std::vector<MonitorInfo> list;
        EnumDisplayMonitors(nullptr, nullptr, AddMonitor, reinterpret_cast<LPARAM>(&list));
        return list;
    }

    _Use_decl_annotations_
    MonitorInfo MonitorForWindow(HWND hwnd)
    {
        std::vector<MonitorInfo> list;
        AddMonitor(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), nullptr, nullptr, reinterpret_cast<LPARAM>(&list));
        return list.empty() ? MonitorInfo{} : list.front();
    }

    _Use_decl_annotations_
    HostWindow::HostWindow(DockManager* manager, WindowId id, bool isMain, xaml::UIElement titleContent,
        xaml::Window existingWindow, controls::Panel contentHost, HostAppearanceAttacher const& attachAppearance, bool namePlate,
        xaml::UIElement trailingContent) :
        m_manager(manager), m_id(id), m_isMain(isMain), m_borrowed(existingWindow != nullptr),
        m_applicationAppearance(static_cast<bool>(attachAppearance)), m_contentHost(contentHost)
    {
        auto failed = wil::scope_exit([this]
            {
                Disconnect();
                CloseOwnedWindow();
            });
        if ((existingWindow && !isMain) || (contentHost && !existingWindow))
        {
            throw winrt::hresult_invalid_argument();
        }

        m_window = existingWindow ? existingWindow : xaml::Window();
        m_appWindow = m_window.AppWindow();
        if (m_borrowed)
        {
            m_previousContent = m_window.Content();
            m_previousExtendsContent = m_window.ExtendsContentIntoTitleBar();
            m_previousTitleHeight = m_appWindow.TitleBar().PreferredHeightOption();
            if (!m_applicationAppearance) m_previousBackdrop = m_window.SystemBackdrop();
        }
        if (contentHost)
        {
            xaml::DependencyObject parent = contentHost;
            while (parent && parent != m_previousContent)
            {
                parent = media::VisualTreeHelper::GetParent(parent);
            }
            if (!parent)
            {
                throw winrt::hresult_invalid_argument();
            }
        }

        auto native = m_window.as<IWindowNative>();
        winrt::check_hresult(native->get_WindowHandle(&m_hwnd));
        DWORD_PTR previous = 0;
        if (GetWindowSubclass(m_hwnd, SubclassProc, 1, &previous))
        {
            throw winrt::hresult_invalid_argument();
        }

        // A borrowed window is the app's, and has the app's icon already.
        if (!m_borrowed)
        {
            SetAppIcon();
        }

        m_root = controls::Grid();
        m_root.Style(DockStyle(m_applicationAppearance ? L"DockWindowRootClear" : L"DockWindowRoot"));
        auto rows = m_root.RowDefinitions();
        m_titleRow = controls::RowDefinition();
        m_titleRow.Height(xaml::GridLengthHelper::FromPixels(32));
        rows.Append(m_titleRow);
        rows.Append(controls::RowDefinition());

        m_titleBar = controls::Grid();
        m_titleBar.Style(DockStyle(m_applicationAppearance ? L"DockTitleBarClear" : L"DockTitleBar"));
        auto cols = m_titleBar.ColumnDefinitions();
        double widths[] = { -1, -1, -1, 0, -1, -1 };

        for (double w : widths)
        {
            controls::ColumnDefinition c;
            c.Width(w < 0 ? xaml::GridLengthHelper::Auto() : (w == 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::FromPixels(w)));
            cols.Append(c);
        }

        if (namePlate && isMain)
        {
            // DockOptions::mainTitleNamePlate: the icon and the name sit on a plate the color of a
            // selected tab, with a divider where the title content starts. The menu side curves
            // like the window's top-left corner (UpdateNamePlateCorner). It only draws: dragging,
            // double-clicking and the caption buttons work through it, and screen readers skip it.
            m_namePlate = controls::Border();
            m_namePlate.Style(DockStyle(L"DockTitleNamePlate"));
            m_namePlate.UseLayoutRounding(false);
            m_namePlate.IsHitTestVisible(false);
            automation::AutomationProperties::SetAccessibilityView(m_namePlate, peers::AccessibilityView::Raw);
            m_namePlate.SizeChanged([this, alive = m_alive](auto&&, auto&&) noexcept
                {
                    if (*alive) UpdateNamePlateCorner();
                });
            controls::Grid::SetColumnSpan(m_namePlate, 2);
            m_titleBar.Children().Append(m_namePlate);

            auto const radius = static_cast<float>(NamePlateCurve);
            auto const divider = static_cast<float>(m_namePlate.BorderThickness().Right);
            media::PathFigure corner;
            corner.StartPoint({ 0, 0 });
            corner.IsClosed(true);
            media::LineSegment top;
            top.Point({ divider + radius, 0 });
            corner.Segments().Append(top);
            media::ArcSegment arc;
            arc.Point({ divider, radius });
            arc.Size({ radius, radius });
            arc.SweepDirection(media::SweepDirection::Counterclockwise);
            corner.Segments().Append(arc);
            media::LineSegment bottom;
            bottom.Point({ 0, radius });
            corner.Segments().Append(bottom);
            media::PathGeometry geometry;
            geometry.Figures().Append(corner);

            m_namePlateCorner = xshapes::Path();
            m_namePlateCorner.Data(geometry);
            m_namePlateCorner.Width(divider + radius);
            m_namePlateCorner.Height(radius);
            m_namePlateCorner.UseLayoutRounding(false);
            m_namePlateCorner.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            m_namePlateCorner.VerticalAlignment(xaml::VerticalAlignment::Top);
            m_namePlateCorner.IsHitTestVisible(false);
            m_namePlateCorner.Visibility(xaml::Visibility::Collapsed);
            automation::AutomationProperties::SetAccessibilityView(m_namePlateCorner, peers::AccessibilityView::Raw);
            xaml::Data::Binding fill;
            fill.Source(m_namePlate);
            fill.Path(xaml::PropertyPath{ L"Background" });
            m_namePlateCorner.SetBinding(xshapes::Shape::FillProperty(), fill);
            media::TranslateTransform offset;
            offset.X(radius);
            m_namePlateCorner.RenderTransform(offset);
            controls::Grid::SetColumnSpan(m_namePlateCorner, 2);
            // Cover only the divider's top, then extend into the menu's corner. Later title
            // children draw their hover, pressed and focus visuals above this noninteractive fill.
            m_titleBar.Children().Append(m_namePlateCorner);
        }

        m_icon = MakeIcon(isMain ? L"\uE80F" : L"\uE737", 13);
        m_icon.Margin(xaml::ThicknessHelper::FromLengths(12, 0, 8, 0));
        m_icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetAccessibilityView(m_icon, peers::AccessibilityView::Raw);
        m_titleBar.Children().Append(m_icon);

        m_title = controls::TextBlock();
        m_title.Style(DockStyle(L"DockTitleText"));
        m_title.MaxWidth(420);
        controls::Grid::SetColumn(m_title, 1);
        m_titleBar.Children().Append(m_title);

        m_titleContent = titleContent;

        if (titleContent)
        {
            if (auto fe = titleContent.try_as<xaml::FrameworkElement>())
            {
                fe.Margin(xaml::ThicknessHelper::FromLengths(m_namePlate ? 4 : 12, 0, 0, 0));
                fe.VerticalAlignment(xaml::VerticalAlignment::Center);
            }

            controls::Grid::SetColumn(titleContent.as<xaml::FrameworkElement>(), 2);
            m_titleBar.Children().Append(titleContent);
        }

        m_pin = primitives::ToggleButton();
        m_pin.Style(DockStyle(L"DockTitleButton"));
        m_pin.Content(MakeIcon(L"\uE718", 13));
        automation::AutomationProperties::SetName(m_pin, text::Get(L"PinOnTop"));
        controls::ToolTipService::SetToolTip(m_pin, winrt::box_value(text::Get(L"PinOnTop")));
        m_lock = primitives::ToggleButton();
        m_lock.Style(DockStyle(L"DockTitleButton"));
        m_lock.Content(MakeIcon(L"\uE785", 13));
        automation::AutomationProperties::SetName(m_lock, text::Get(L"LockPaneDragging"));
        controls::ToolTipService::SetToolTip(m_lock, winrt::box_value(text::Get(L"LockPaneDragging")));
        m_lock.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                bool wanted = m_lock.IsChecked() && m_lock.IsChecked().Value();

                if (wanted != m_manager->DraggingLocked())
                {
                    m_manager->SetDraggingLocked(wanted);
                    m_manager->ReportGesture(L"window.lockDragging", { { L"On", wanted ? L"Yes" : L"No" } });
                }
            });

        m_titleButtons = controls::StackPanel();
        auto titleButtons = m_titleButtons;
        titleButtons.Orientation(controls::Orientation::Horizontal);
        titleButtons.Spacing(2);
        controls::Grid::SetColumn(titleButtons, 4);
        if (trailingContent) { titleButtons.Children().Append(trailingContent); }
        m_paneMenu = controls::Button();
        m_paneMenu.Style(DockStyle(L"DockIconButton"));
        m_paneMenu.Width(32);
        m_paneMenu.Height(28);
        m_paneMenu.Content(MakeIcon(L"\uE70D", 12));
        m_paneMenu.Visibility(xaml::Visibility::Collapsed);
        m_paneMenu.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                if (!m_filledPane.empty())
                {
                    m_manager->ShowPaneMenu(m_filledPane, false);
                }
            });
        titleButtons.Children().Append(m_paneMenu);
        titleButtons.Children().Append(m_lock);
        m_pin.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                bool wanted = m_pin.IsChecked() && m_pin.IsChecked().Value();

                if (wanted != m_pinned && m_manager->TogglePinned(m_id))
                {
                    m_manager->ReportGesture(L"window.pin", { { L"Window", m_manager->WindowArg(m_id) }, { L"On", wanted ? L"Yes" : L"No" } });
                }
            });
        titleButtons.Children().Append(m_pin);
        m_titleBar.Children().Append(titleButtons);
        MakeCaptionButtons();
        m_root.Children().Append(m_titleBar);

        m_backdrop = controls::Grid();
        m_backdrop.IsHitTestVisible(false);
        if (m_applicationAppearance)
        {
            controls::Grid::SetRowSpan(m_backdrop, 2);
            controls::Canvas::SetZIndex(m_backdrop, -1);
        }
        else
        {
            controls::Grid::SetRow(m_backdrop, 1);
        }
        m_root.Children().Append(m_backdrop);

        m_dockArea = controls::Grid();
        controls::Grid::SetRow(m_dockArea, 1);
        m_root.Children().Append(m_dockArea);

        m_layer = controls::Grid();
        controls::Grid::SetRowSpan(m_layer, 2);
        controls::Canvas::SetZIndex(m_layer, 100);
        m_root.Children().Append(m_layer);

        m_root.PreviewKeyDown([this, alive = m_alive](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (!*alive) return;
                if (m_manager->OnPreviewKey(m_id, args.Key(), true))
                {
                    args.Handled(true);
                }
            });

        m_root.PreviewKeyUp([this, alive = m_alive](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (!*alive) return;
                if (m_manager->OnPreviewKey(m_id, args.Key(), false))
                {
                    args.Handled(true);
                }
            });

        // Touch or pen widens the splitters' hit areas; a mouse moving narrows them again.
        auto noteDevice = input::PointerEventHandler([this, alive = m_alive](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (*alive) m_manager->NoteInputDevice(args.Pointer().PointerDeviceType());
            });
        m_root.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(noteDevice), true);
        m_root.AddHandler(xaml::UIElement::PointerMovedEvent(), winrt::box_value(noteDevice), true);

        if (m_contentHost)
        {
            m_contentHost.Children().Append(m_root);
        }
        else
        {
            m_window.Content(m_root);
        }
        m_contentAttached = true;
        m_chromeChanged = true;
        m_window.ExtendsContentIntoTitleBar(true);
        m_window.SetTitleBar(m_titleBar);

        // Our own caption buttons replace Windows' (which only come at 32 or 48 epx). If Windows
        // won't hide its own, ours step aside and leave the room for them.
        try
        {
            m_appWindow.TitleBar().PreferredHeightOption(uiwin::TitleBarHeightOption::Collapsed);
        }
        catch (winrt::hresult_error const&)
        {
            LOG_CAUGHT_EXCEPTION();
            m_captionButtons.Children().Clear();
            m_captionButtons.Width(138);
            m_minButton = nullptr;
            m_maxButton = nullptr;
            m_closeButton = nullptr;
        }

        winrt::check_hresult(SetWindowSubclass(m_hwnd, SubclassProc, 1, reinterpret_cast<DWORD_PTR>(this)) ? S_OK : E_FAIL);

        m_closingEvent = m_appWindow.Closing([this, alive = m_alive](auto&&, uiwin::AppWindowClosingEventArgs const& args)
            {
                if (!*alive || closing || args.Cancel())
                {
                    return;
                }

                try
                {
                    // The app may keep the main window open to ask first (unsaved changes); it closes it itself after.
                    if (m_isMain && !m_manager->MainMayClose())
                    {
                        args.Cancel(true);
                        return;
                    }

                    if (!m_isMain)
                    {
                        // The manager closes it once the layout says so.
                        args.Cancel(true);
                        m_manager->OnWindowClosing(m_id);
                    }
                    else
                    {
                        BeginMainClose();
                    }
                }
                catch (...)
                {
                    args.Cancel(true);
                    LOG_CAUGHT_EXCEPTION();
                }
            });

        m_changedEvent = m_appWindow.Changed([this, alive = m_alive](auto&&, uiwin::AppWindowChangedEventArgs const& args)
            {
                if (!*alive || closing) return;
                if (args.DidPresenterChange() || args.DidSizeChange() || args.DidVisibilityChange())
                {
                    UpdateMaximizeGlyph();

                    bool minimized = IsMinimized();

                    if (minimized != m_wasMinimized)
                    {
                        m_wasMinimized = minimized;
                        m_manager->OnWindowMinimizedChanged(m_id, minimized);
                    }
                }
            });

        if (attachAppearance)
        {
            m_releaseAppearance = attachAppearance({ m_id, m_isMain, m_window, m_root, m_titleBar, m_backdrop });
        }

        ApplyAppearance(m_manager->ShownAppearance(), m_manager->Sizes());
        KeepStartFocusOffTheMenus();

        // Windows' tablet mode is read through a window, so look again once the main one exists.
        if (m_isMain)
        {
            m_window.DispatcherQueue().TryEnqueue([owner = m_manager, alive = m_alive]
                {
                    if (*alive) Guarded(L"posture", [owner] { owner->RecheckPosture(); });
                });
        }
        failed.release();
    }

    HostWindow::~HostWindow()
    {
        Disconnect();
        CloseOwnedWindow();
    }

    void HostWindow::SetAppIcon() noexcept
    {
        try
        {
            auto const module = GetModuleHandleW(nullptr);
            std::wstring name;
            EnumResourceNamesW(module, RT_GROUP_ICON, FirstIconGroup, reinterpret_cast<LONG_PTR>(&name));

            if (name.empty())
            {
                return;
            }

            // Each size loaded on its own: one stretched to the other looks muddy.
            m_largeIcon.reset(static_cast<HICON>(LoadImageW(module, name.c_str(), IMAGE_ICON,
                GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR)));
            m_smallIcon.reset(static_cast<HICON>(LoadImageW(module, name.c_str(), IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR)));

            if (m_largeIcon)
            {
                SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(m_largeIcon.get()));
            }

            if (m_smallIcon)
            {
                SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(m_smallIcon.get()));
            }
        }
        CATCH_LOG();
    }

    void HostWindow::CloseOwnedWindow() noexcept
    {
        if (!m_borrowed && !m_closed && m_window && (!m_hwnd || IsWindow(m_hwnd)))
        {
            try
            {
                Close();
            }
            CATCH_LOG();
        }
    }

    void HostWindow::BeginMainClose()
    {
        if (closing)
        {
            return;
        }

        closing = true;
        auto failed = wil::scope_exit([this] { closing = false; });
        m_manager->OnWindowClosing(m_id);
        ReleaseAppearance();
        failed.release();
    }

    void HostWindow::CloseApprovedMain()
    {
        BeginMainClose();
        Close();
    }

    void HostWindow::ReleaseAppearance() noexcept
    {
        auto release = std::exchange(m_releaseAppearance, {});
        if (release)
        {
            try
            {
                release();
            }
            CATCH_LOG();
        }
    }

    void HostWindow::Disconnect() noexcept
    {
        *m_alive = false;
        ReleaseAppearance();
        // Each token is cleared before it's removed, so a second Disconnect removes nothing. If a
        // removal fails, the handler stays registered but does nothing: alive is false. The
        // projected remove overloads discard the returned HRESULT, so call the interface method
        // directly to log a failure.
        auto const appWindow = static_cast<winrt::impl::abi_t<uiwin::IAppWindow>*>(
            winrt::get_abi(static_cast<uiwin::IAppWindow const&>(m_appWindow)));
        if (auto token = std::exchange(m_closingEvent, {}); token && appWindow)
        {
            LOG_IF_FAILED(static_cast<HRESULT>(appWindow->remove_Closing(token)));
        }

        if (auto token = std::exchange(m_changedEvent, {}); token && appWindow)
        {
            LOG_IF_FAILED(static_cast<HRESULT>(appWindow->remove_Changed(token)));
        }

        m_activatedEvent.revoke();
        m_rootChangedEvent.revoke();
        m_menuLayoutEvent.revoke();
        m_pictureSizeChanged.revoke();
        try
        {
            if (m_pictureTimer) m_pictureTimer.Stop();
        }
        CATCH_LOG();

        for (auto child : m_childWindows)
        {
            DWORD_PTR owner = 0;
            if (GetWindowSubclass(child, ChildProc, 2, &owner) && owner == reinterpret_cast<DWORD_PTR>(this))
            {
                RemoveWindowSubclass(child, ChildProc, 2);
            }
        }
        m_childWindows.clear();

        DWORD_PTR owner = 0;
        if (m_hwnd && GetWindowSubclass(m_hwnd, SubclassProc, 1, &owner) && owner == reinterpret_cast<DWORD_PTR>(this))
        {
            RemoveWindowSubclass(m_hwnd, SubclassProc, 1);
        }

        try
        {
            if (m_borrowed && m_contentAttached)
            {
                if (m_contentHost)
                {
                    uint32_t index = 0;
                    if (m_contentHost.Children().IndexOf(m_root, index)) m_contentHost.Children().RemoveAt(index);
                }
                else if (m_window.Content() == m_root)
                {
                    m_window.Content(m_previousContent);
                }
                m_contentAttached = false;
            }
        }
        CATCH_LOG();

        try
        {
            if (m_borrowed && m_chromeChanged && m_hwnd && IsWindow(m_hwnd))
            {
                m_window.SetTitleBar(nullptr);
                m_window.ExtendsContentIntoTitleBar(m_previousExtendsContent);
                m_appWindow.TitleBar().PreferredHeightOption(m_previousTitleHeight);
                if (!m_applicationAppearance) m_window.SystemBackdrop(m_previousBackdrop);
                auto source = winrt::Microsoft::UI::Input::InputNonClientPointerSource::GetForWindowId(m_appWindow.Id());
                source.ClearRegionRects(winrt::Microsoft::UI::Input::NonClientRegionKind::Maximize);
            }
        }
        CATCH_LOG();

        try
        {
            if (m_titleBar) m_titleBar.Children().Clear();
        }
        CATCH_LOG();
    }

    _Use_decl_annotations_
    LRESULT CALLBACK HostWindow::SubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto self = reinterpret_cast<HostWindow*>(data);

        switch (message)
        {
        case WM_ENTERSIZEMOVE:
            self->moving = true;
            GetWindowRect(hwnd, &self->moveStartRect);
            GetCursorPos(&self->moveStartCursor);
            Guarded(L"move start", [&] { self->m_manager->OnWindowMoveSizeStart(self->m_id); });
            break;
        case WM_MOVING:
            Guarded(L"moving", [&] { self->m_manager->OnWindowMoving(self->m_id); });
            break;
        case WM_EXITSIZEMOVE:
            self->moving = false;
            Guarded(L"move end", [&] { self->m_manager->OnWindowMoveSizeEnd(self->m_id); });
            break;
        case WM_SYSCHAR:
        {
            bool swallow = self->m_manager->TakeSysCharSwallow();
            Trace(std::format(L"WM_SYSCHAR {:#x} at top window dropped={}", wParam, swallow));

            if (swallow)
            {
                return 0;
            }

            break;
        }
        case WM_SYSCOMMAND:
            // A character from WinUI's own input window arrives as a menu key with that
            // character; after a handled Alt shortcut it would only beep.
            if ((wParam & 0xFFF0) == SC_KEYMENU)
            {
                bool swallow = lParam != 0 && self->m_manager->TakeSysCharSwallow();
                Trace(std::format(L"SC_KEYMENU {:#x} dropped={}", lParam, swallow));

                if (swallow)
                {
                    return 0;
                }
            }

            break;
        case WM_SETTINGCHANGE:
            if (lParam)
            {
                Guarded(L"setting change", [&] { self->m_manager->OnSettingChange(reinterpret_cast<wchar_t const*>(lParam)); });
            }

            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, SubclassProc, 1);
            self->m_hwnd = nullptr;
            break;
        default:
            break;
        }

        return DefSubclassProc(hwnd, message, wParam, lParam);
    }

    _Use_decl_annotations_
    LRESULT CALLBACK HostWindow::ChildProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto self = reinterpret_cast<HostWindow*>(data);

        if (message == WM_SYSCHAR)
        {
            wchar_t cls[64]{};
            GetClassNameW(hwnd, cls, 64);
            bool swallow = self->m_manager->TakeSysCharSwallow();
            Trace(std::format(L"WM_SYSCHAR {:#x} at child {} dropped={}", wParam, cls, swallow));

            if (swallow)
            {
                return 0;
            }
        }

        if (message == WM_NCDESTROY)
        {
            RemoveWindowSubclass(hwnd, ChildProc, 2);
            self->m_childWindows.erase(hwnd);
        }

        return DefSubclassProc(hwnd, message, wParam, lParam);
    }

    _Use_decl_annotations_
    BOOL CALLBACK HostWindow::HookChild(HWND child, LPARAM data)
    {
        auto self = reinterpret_cast<HostWindow*>(data);
        Guarded(L"child window hook", [&]
            {
                DWORD_PTR owner = 0;
                GetWindowSubclass(child, ChildProc, 2, &owner);
                self->m_childWindows.insert(child);
                winrt::check_hresult(SetWindowSubclass(child, ChildProc, 2, static_cast<DWORD_PTR>(data)) ? S_OK : E_FAIL);
                if (owner && owner != static_cast<DWORD_PTR>(data))
                {
                    reinterpret_cast<HostWindow*>(owner)->m_childWindows.erase(child);
                }
            });
        return TRUE;
    }

    void HostWindow::HookChildWindows()
    {
        if (m_hwnd)
        {
            EnumChildWindows(m_hwnd, HookChild, reinterpret_cast<LPARAM>(this));
        }
    }

    _Use_decl_annotations_
    void HostWindow::SetTitle(std::wstring const& name, std::wstring const& accessibleName)
    {
        m_title.Text(name);
        m_appWindow.Title(accessibleName);
    }

    _Use_decl_annotations_
    void HostWindow::SetPinned(bool pinned)
    {
        m_pinned = pinned;

        if (auto presenter = Presenter(m_appWindow))
        {
            presenter.IsAlwaysOnTop(pinned);
        }

        m_pin.IsChecked(pinned);
        m_pin.Content(MakeIcon(pinned ? L"\uE840" : L"\uE718", 13));
        controls::ToolTipService::SetToolTip(m_pin, winrt::box_value(pinned ? text::Get(L"PinnedOnTopClickToUnpin") : text::Get(L"PinOnTop")));
    }

    _Use_decl_annotations_
    void HostWindow::SetFilledPane(PaneId const& pane, std::wstring const& title)
    {
        m_filledPane = pane;
        m_paneMenu.Visibility(pane.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

        if (!pane.empty())
        {
            automation::AutomationProperties::SetName(m_paneMenu, text::Format(L"MenuFor", { title }));
            controls::ToolTipService::SetToolTip(m_paneMenu, winrt::box_value(text::Format(L"PaneMenuTooltip", { title })));
        }
    }

    _Use_decl_annotations_
    void HostWindow::SetLocked(bool locked)
    {
        m_lock.IsChecked(locked);
        m_lock.Content(MakeIcon(locked ? L"\uE72E" : L"\uE785", 13));
        controls::ToolTipService::SetToolTip(m_lock, winrt::box_value(locked ? text::Get(L"DraggingLockedClickToUnlock") : text::Get(L"LockPaneDragging")));
    }

    _Use_decl_annotations_
    void HostWindow::Place(Placement const& placement)
    {
        if (!placement.bounds.Empty())
        {
            m_appWindow.MoveAndResize(winrt::Windows::Graphics::RectInt32{ placement.bounds.x, placement.bounds.y, placement.bounds.width, placement.bounds.height });
        }

        if (auto presenter = Presenter(m_appWindow))
        {
            if (placement.maximized)
            {
                presenter.Maximize();
            }
            else if (presenter.State() == uiwin::OverlappedPresenterState::Maximized)
            {
                presenter.Restore();
            }
        }
    }

    _Use_decl_annotations_
    bool HostWindow::PlaceRestored(Placement const& placement)
    {
        auto const presenter = Presenter(m_appWindow);

        if (!presenter || placement.bounds.Empty())
        {
            return false;
        }

        if (presenter.State() != uiwin::OverlappedPresenterState::Restored)
        {
            presenter.Restore(false);
        }

        winrt::Windows::Graphics::RectInt32 const bounds{ placement.bounds.x, placement.bounds.y, placement.bounds.width, placement.bounds.height };
        auto const current = uiwin::DisplayArea::GetFromWindowId(m_appWindow.Id(), uiwin::DisplayAreaFallback::Nearest);
        auto const target = uiwin::DisplayArea::GetFromRect(bounds, uiwin::DisplayAreaFallback::Nearest);

        if (current && target && current.DisplayId().Value != target.DisplayId().Value)
        {
            constexpr int32_t crossing = 200;
            m_appWindow.MoveAndResize(winrt::Windows::Graphics::RectInt32{ bounds.X, bounds.Y, std::min(bounds.Width, crossing), std::min(bounds.Height, crossing) });
        }

        m_appWindow.MoveAndResize(bounds);
        return true;
    }

    _Use_decl_annotations_
    bool HostWindow::PutBack(Rect const& bounds)
    {
        if (!m_hwnd || bounds.Empty())
        {
            return false;
        }

        // SetWindowPos, as the drag moved it, so a maximized window stays maximized.
        UINT const flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE;
        RECT const target{ bounds.x, bounds.y, bounds.Right(), bounds.Bottom() };
        bool crossed = true;

        if (MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST) != MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST))
        {
            constexpr int32_t crossing = 200;
            crossed = LOG_IF_WIN32_BOOL_FALSE(SetWindowPos(m_hwnd, nullptr, bounds.x, bounds.y, std::min(bounds.width, crossing), std::min(bounds.height, crossing), flags)) != FALSE;
        }

        // Even if crossing failed, the window still goes as near its old place as it can.
        bool const placed = LOG_IF_WIN32_BOOL_FALSE(SetWindowPos(m_hwnd, nullptr, bounds.x, bounds.y, bounds.width, bounds.height, flags)) != FALSE;
        return crossed && placed;
    }

    Placement HostWindow::CurrentPlacement() const
    {
        Placement p;
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        GetWindowPlacement(m_hwnd, &wp);
        p.maximized = wp.showCmd == SW_SHOWMAXIMIZED || (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED));
        RECT r{};

        if (IsZoomed(m_hwnd) || IsIconic(m_hwnd))
        {
            // The normal position is in workspace coordinates; move it to screen coordinates.
            r = wp.rcNormalPosition;
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi);
            OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
        }
        else
        {
            GetWindowRect(m_hwnd, &r);
        }

        p.bounds = Rect{ r.left, r.top, r.right - r.left, r.bottom - r.top };
        auto monitor = MonitorForWindow(m_hwnd);
        p.monitor = monitor.name;
        p.monitorRect = monitor.rect;
        p.dpi = monitor.dpi;
        return p;
    }

    double HostWindow::Scale() const
    {
        if (auto root = m_root.XamlRoot())
        {
            return root.RasterizationScale();
        }

        return GetDpiForWindow(m_hwnd) / 96.0;
    }

    bool HostWindow::IsMinimized() const
    {
        auto presenter = Presenter(m_appWindow);
        return presenter && presenter.State() == uiwin::OverlappedPresenterState::Minimized;
    }

    bool HostWindow::IsVisible() const
    {
        return m_appWindow.IsVisible();
    }

    _Use_decl_annotations_
    void HostWindow::Show(bool activate)
    {
        m_appWindow.Show(activate);

        if (activate)
        {
            m_window.Activate();
        }
    }

    void HostWindow::Hide()
    {
        m_appWindow.Hide();
    }

    void HostWindow::Close()
    {
        if (m_closed)
        {
            return;
        }
        closing = true;
        ReleaseAppearance();
        m_window.Close();
        m_closed = true;
    }

    _Use_decl_annotations_
    Rect HostWindow::ScreenRect(xaml::FrameworkElement const& element) const
    {
        auto bounds = element.TransformToVisual(nullptr).TransformBounds(foundation::Rect{ 0, 0, static_cast<float>(element.ActualWidth()), static_cast<float>(element.ActualHeight()) });
        POINT origin{ 0, 0 };
        ClientToScreen(m_hwnd, &origin);
        double scale = Scale();
        return Rect{
            origin.x + static_cast<int32_t>(std::lround(bounds.X * scale)),
            origin.y + static_cast<int32_t>(std::lround(bounds.Y * scale)),
            static_cast<int32_t>(std::lround(bounds.Width * scale)),
            static_cast<int32_t>(std::lround(bounds.Height * scale)),
        };
    }
}
