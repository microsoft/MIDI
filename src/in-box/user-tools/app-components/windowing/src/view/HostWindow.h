// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// One top-level window the manager owns: the main window or a floating window. It has a title
// bar (name, the app's own content in the main window, the pin button), the dock area the
// manager builds into, and a layer above both for banners and the switcher.
//
// It also watches the window's own messages, so the manager knows when Windows starts and ends
// moving it (a drag to dock) and when it's minimized.

#pragma once

#include "Appearance.h"
#include "BackdropPicture.h"
#include "DockLayout.h"
#include "DockControls.h"
#include "Geometry.h"
#include "HostAppearance.h"

namespace docking::ui
{
    class DockManager;

    class HostWindow
    {
    public:
        HostWindow(_In_ DockManager* manager, _In_ WindowId id, _In_ bool isMain, _In_ xaml::UIElement titleContent,
            _In_ xaml::Window existingWindow = nullptr, _In_ controls::Panel contentHost = nullptr,
            _In_ HostAppearanceAttacher const& attachAppearance = {}, _In_ bool namePlate = false,
            _In_ xaml::UIElement trailingContent = nullptr);
        ~HostWindow();

        HostWindow(HostWindow const&) = delete;
        HostWindow& operator=(HostWindow const&) = delete;

        WindowId Id() const { return m_id; }
        bool IsMain() const { return m_isMain; }
        bool IsBorrowed() const { return m_borrowed; }
        HWND Hwnd() const { return m_hwnd; }
        xaml::Window Window() const { return m_window; }
        uiwin::AppWindow AppWindow() const { return m_appWindow; }
        controls::Grid DockArea() const { return m_dockArea; }
        controls::Grid Layer() const { return m_layer; }
        xaml::UIElement Root() const { return m_root; }

        void SetTitle(_In_ std::wstring const& name, _In_ std::wstring const& accessibleName);
        void SetPinned(_In_ bool pinned);
        bool Pinned() const { return m_pinned; }
        void SetLocked(_In_ bool locked);

        // While one pane fills the window its tab row is hidden, and its menu button sits in the
        // title bar instead. An empty pane hides the button.
        void SetFilledPane(_In_ PaneId const& pane, _In_ std::wstring const& title);
        xaml::FrameworkElement PaneMenuButton() const { return m_paneMenu; }
        void Place(_In_ Placement const& placement);

        // Reset window positions and sizes: out of minimized or maximized without taking focus, then
        // moved to placement's bounds. A window bound for another monitor crosses small and takes its
        // size there, so Windows doesn't rescale the size for the monitor it left. False, with nothing
        // changed, while another presenter (full screen, say) owns the window's rectangle.
        bool PlaceRestored(_In_ Placement const& placement);

        // Esc ended a drag that moved this window whole: back to bounds, its rectangle before the
        // drag, still maximized or not as it was, without taking focus. Coming back from another
        // monitor, it crosses small and takes its size there, so Windows doesn't rescale the size
        // for the monitor it left. True once it's back. False if there's no window or rectangle, or
        // if a move failed, with Windows' error logged.
        bool PutBack(_In_ Rect const& bounds);
        Placement CurrentPlacement() const;
        double Scale() const;
        bool IsMinimized() const;
        bool IsVisible() const;
        void Show(_In_ bool activate);
        void Hide();
        void Close();
        void CloseApprovedMain();
        void CloseOwnedWindow() noexcept;

        // Screen rectangle (physical pixels) of an element in this window.
        Rect ScreenRect(_In_ xaml::FrameworkElement const& element) const;

        // Title bar height and fonts, caption buttons, and the backdrop behind the dock area
        // (HostWindowAppearance.cpp).
        void ApplyAppearance(_In_ Appearance const& appearance, _In_ DensitySizes const& sizes);

        std::map<NodeId, std::unique_ptr<GroupView>> groups;
        std::map<NodeId, controls::Grid> splits;
        std::map<NodeId, std::vector<double>> splitMins;   // each split's children's minimums, for FitSplit
        std::map<NodeId, std::vector<bool>> splitFit;      // each split's children that are as big as their content (bars)
        std::map<Side, winrt::com_ptr<DockTabStrip>> edgeStrips;
        xaml::FrameworkElement slideOut{ nullptr };
        bool hiddenWithMain = false;
        RECT moveStartRect{};
        POINT moveStartCursor{};
        bool moving = false;
        bool closing = false;

    private:
        static LRESULT CALLBACK SubclassProc(_In_ HWND hwnd, _In_ UINT message, _In_ WPARAM wParam, _In_ LPARAM lParam, _In_ UINT_PTR id, _In_ DWORD_PTR data);
        static LRESULT CALLBACK ChildProc(_In_ HWND hwnd, _In_ UINT message, _In_ WPARAM wParam, _In_ LPARAM lParam, _In_ UINT_PTR id, _In_ DWORD_PTR data);
        static BOOL CALLBACK HookChild(_In_ HWND child, _In_ LPARAM data);
        void Disconnect() noexcept;
        void ReleaseAppearance() noexcept;
        void BeginMainClose();

    public:
        // WinUI sends keys to child windows of its own. After an Alt shortcut the manager handled,
        // the leftover character goes there and beeps, so those windows are hooked too.
        void HookChildWindows();

    private:

        DockManager* m_manager;
        WindowId m_id;
        bool m_isMain;
        bool m_borrowed = false;
        bool m_closed = false;
        bool m_applicationAppearance = false;
        HostAppearanceCleanup m_releaseAppearance;
        bool m_contentAttached = false;
        bool m_chromeChanged = false;
        bool m_previousExtendsContent = false;
        uiwin::TitleBarHeightOption m_previousTitleHeight = uiwin::TitleBarHeightOption::Standard;
        xaml::UIElement m_previousContent{ nullptr };
        media::SystemBackdrop m_previousBackdrop{ nullptr };
        controls::Panel m_contentHost{ nullptr };
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
        std::set<HWND> m_childWindows;
        // Plain tokens, removed through m_appWindow in Disconnect: an auto_revoke revoker keeps a
        // weak reference to its source, and AppWindow doesn't give one.
        winrt::event_token m_closingEvent{};
        winrt::event_token m_changedEvent{};
        xaml::Window::Activated_revoker m_activatedEvent;
        xaml::XamlRoot::Changed_revoker m_rootChangedEvent;
        controls::MenuBar m_fittedMenu{ nullptr };
        xaml::FrameworkElement::LayoutUpdated_revoker m_menuLayoutEvent;
        bool m_pinned = false;
        xaml::Window m_window{ nullptr };
        uiwin::AppWindow m_appWindow{ nullptr };
        HWND m_hwnd = nullptr;

        // A window the manager makes gets the executable's own icon, as the app's main window
        // has. WinUI leaves it blank otherwise, so Alt+Tab and the taskbar show a generic one.
        // Freed with the host, after the window is closed.
        wil::unique_hicon m_largeIcon;
        wil::unique_hicon m_smallIcon;
        void SetAppIcon() noexcept;
        controls::Grid m_root{ nullptr };
        controls::Grid m_titleBar{ nullptr };
        controls::TextBlock m_title{ nullptr };
        // DockOptions::mainTitleNamePlate: drawn behind the icon and the title. Null when it's off.
        controls::Border m_namePlate{ nullptr };
        xshapes::Path m_namePlateCorner{ nullptr };

        // The radius Windows 11 gives a window's corners, in epx. The menu side of the divider
        // curves like the window's top-left corner; the title keeps its existing room before it.
        static constexpr double NamePlateCurve = 8;

        primitives::ToggleButton m_pin{ nullptr };
        primitives::ToggleButton m_lock{ nullptr };
        controls::Button m_paneMenu{ nullptr };
        PaneId m_filledPane;
        controls::Grid m_dockArea{ nullptr };
        controls::Grid m_layer{ nullptr };
        bool m_wasMinimized = false;

        // Appearance (HostWindowAppearance.cpp). Our own caption buttons replace Windows' so the
        // title bar can be shorter than 32 epx; the maximize button is a non-client Maximize region,
        // so Windows still answers HTMAXBUTTON there and shows Snap layouts.
        controls::RowDefinition m_titleRow{ nullptr };
        controls::FontIcon m_icon{ nullptr };
        controls::StackPanel m_titleButtons{ nullptr };
        controls::StackPanel m_captionButtons{ nullptr };
        controls::Button m_minButton{ nullptr };
        controls::Button m_maxButton{ nullptr };
        controls::Button m_closeButton{ nullptr };
        controls::Grid m_backdrop{ nullptr };
        std::wstring m_backdropPicture;
        BackdropKind m_material = BackdropKind::Theme;   // the system backdrop: Mica, Acrylic, or none (Theme)

        // A Fill picture is made for this window's own size (FillTarget) and made again a moment
        // after a resize that changes it, never while the size is still changing.
        Backdrop m_picture;
        std::wstring m_pictureToken;
        FillTarget m_pictureTarget;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_pictureTimer{ nullptr };
        bool m_pictureSizeHooked = false;
        xaml::FrameworkElement::SizeChanged_revoker m_pictureSizeChanged;
        void RequestPicture();
        void MakeCaptionButtons();
        void UpdateCaptionRegions();
        void UpdateMaximizeGlyph();
        void UpdateNamePlateCorner() noexcept;
        void ApplyBackdrop(_In_ Backdrop const& backdrop);

        // The app's title content (the main window's menus), fitted to the title bar's height.
        xaml::UIElement m_titleContent{ nullptr };
        void FitTitleContent(_In_ Appearance const& appearance, _In_ DensitySizes const& sizes);

        // At start, focus goes to the panes, not to the first menu.
        void KeepStartFocusOffTheMenus();
    };

    std::vector<MonitorInfo> EnumerateMonitors();
    MonitorInfo MonitorForWindow(_In_ HWND hwnd);
}
