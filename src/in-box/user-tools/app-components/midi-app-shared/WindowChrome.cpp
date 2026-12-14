// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "WindowChrome.h"
#include "PopupBackdrop.h"

#include <robuffer.h>

namespace backdrops = ::winrt::Microsoft::UI::Composition::SystemBackdrops;
namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuw = ::winrt::Microsoft::UI::Windowing;

// the linker supplies this; it is the HINSTANCE of the module holding the icon resource
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace midiapp
{
    HWND WindowChrome::WindowHandle() const noexcept
    {
        // A tool can disable its chrome while its window is still in use.
        auto const window = m_elements.Window ? m_elements.Window : m_windowForHandle.get();
        if (!window)
        {
            return nullptr;
        }

        HWND handle{ nullptr };

        if (auto const native = window.try_as<::IWindowNative>())
        {
            LOG_IF_FAILED(native->get_WindowHandle(&handle));
        }

        return handle;
    }

    namespace
    {
        winrt::Windows::UI::Color ColorFromArgb(uint32_t argb) noexcept
        {
            winrt::Windows::UI::Color color{};

            color.A = static_cast<uint8_t>((argb >> 24) & 0xFF);
            color.R = static_cast<uint8_t>((argb >> 16) & 0xFF);
            color.G = static_cast<uint8_t>((argb >> 8) & 0xFF);
            color.B = static_cast<uint8_t>(argb & 0xFF);

            return color;
        }

        wux::Media::Imaging::WriteableBitmap IconToBitmap(
            _In_ HICON const icon,
            _In_ int32_t const sizePixels) noexcept
        {
            ICONINFO info{};

            if (!::GetIconInfo(icon, &info))
            {
                return nullptr;
            }

            wil::unique_hbitmap colorBitmap{ info.hbmColor };
            wil::unique_hbitmap maskBitmap{ info.hbmMask };

            if (!colorBitmap)
            {
                return nullptr;
            }

            BITMAPINFO bitmapInfo{};
            bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bitmapInfo.bmiHeader.biWidth = sizePixels;
            bitmapInfo.bmiHeader.biHeight = -sizePixels;      // negative for a top down DIB
            bitmapInfo.bmiHeader.biPlanes = 1;
            bitmapInfo.bmiHeader.biBitCount = 32;
            bitmapInfo.bmiHeader.biCompression = BI_RGB;

            std::vector<uint8_t> pixels(static_cast<size_t>(sizePixels) * sizePixels * 4);

            // CreateCompatibleDC pairs with DeleteDC, which is what wil::unique_hdc does. A DC
            // from GetDC would need ReleaseDC instead.
            wil::unique_hdc memoryDC{ ::CreateCompatibleDC(nullptr) };

            if (!memoryDC)
            {
                return nullptr;
            }

            if (::GetDIBits(memoryDC.get(), colorBitmap.get(), 0, sizePixels,
                    pixels.data(), &bitmapInfo, DIB_RGB_COLORS) == 0)
            {
                return nullptr;
            }

            // WriteableBitmap wants premultiplied BGRA; an icon's color bitmap carries straight
            // alpha, so without this every semi transparent edge pixel reads too bright.
            for (size_t i = 0; i < pixels.size(); i += 4)
            {
                auto const alpha = pixels[i + 3];

                pixels[i + 0] = static_cast<uint8_t>((pixels[i + 0] * alpha) / 255);
                pixels[i + 1] = static_cast<uint8_t>((pixels[i + 1] * alpha) / 255);
                pixels[i + 2] = static_cast<uint8_t>((pixels[i + 2] * alpha) / 255);
            }

            wux::Media::Imaging::WriteableBitmap bitmap{ sizePixels, sizePixels };

            auto buffer = bitmap.PixelBuffer();

            auto byteAccess = buffer.as<::Windows::Storage::Streams::IBufferByteAccess>();

            uint8_t* destination{ nullptr };

            if (FAILED(byteAccess->Buffer(&destination)) ||
                destination == nullptr ||
                buffer.Capacity() < pixels.size())
            {
                return nullptr;
            }

            memcpy(destination, pixels.data(), pixels.size());

            bitmap.Invalidate();

            return bitmap;
        }
    }

    wux::Media::Imaging::WriteableBitmap WindowChrome::LoadIconImageSource(
        uint16_t const resourceId,
        int32_t const sizePixels) noexcept
    {
        try
        {
            if (sizePixels <= 0)
            {
                return nullptr;
            }

            auto const instance = reinterpret_cast<HINSTANCE>(&__ImageBase);

            wil::unique_hicon icon{ static_cast<HICON>(::LoadImageW(
                instance, MAKEINTRESOURCEW(resourceId), IMAGE_ICON, sizePixels, sizePixels, LR_DEFAULTCOLOR)) };

            if (!icon)
            {
                return nullptr;
            }

            return IconToBitmap(icon.get(), sizePixels);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            return nullptr;
        }
    }

    _Use_decl_annotations_
    wux::Media::Imaging::WriteableBitmap WindowChrome::LoadIconImageSourceFromFile(
        std::wstring const& executablePath,
        int32_t const sizePixels) noexcept
    {
        try
        {
            if (sizePixels <= 0 || executablePath.empty())
            {
                return nullptr;
            }

            // Resource only mapping: no code from the other executable is run, and no DllMain
            // or static initializer in it is given a chance to execute.
            wil::unique_hmodule module{ ::LoadLibraryExW(
                executablePath.c_str(),
                nullptr,
                LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE) };

            if (!module)
            {
                return nullptr;
            }

            // Every tool in this family puts its application icon at resource id 1, which is
            // also what Explorer picks.
            wil::unique_hicon icon{ static_cast<HICON>(::LoadImageW(
                module.get(), MAKEINTRESOURCEW(1), IMAGE_ICON, sizePixels, sizePixels, LR_DEFAULTCOLOR)) };

            if (!icon)
            {
                return nullptr;
            }

            return IconToBitmap(icon.get(), sizePixels);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            return nullptr;
        }
    }

    wuw::AppWindow WindowChrome::GetAppWindow() const noexcept
    {
        try
        {
            if (m_elements.Window == nullptr)
            {
                return nullptr;
            }

            return m_elements.Window.AppWindow();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    WindowChrome::~WindowChrome() noexcept
    {
        Shutdown();
    }

    _Use_decl_annotations_
    void WindowChrome::Initialize(WindowChromeElements const& elements, MidiAppSettings& settings) noexcept
    {
        try
        {
            Shutdown();
            m_appearanceOnly = false;
            m_elements = elements;
            m_windowForHandle = winrt::make_weak(elements.Window);
            m_settings = &settings;

            m_elements.Window.ExtendsContentIntoTitleBar(true);

            if (m_elements.TitleBar != nullptr)
            {
                m_elements.Window.SetTitleBar(m_elements.TitleBar);
            }

            ApplyTitleBarColors();
            UpdateTitleBarInsets();
            ApplyTheme();
            ApplyAlwaysOnTop();

            // A window that starts minimized cannot be measured yet, and nothing else in the
            // window changes when it is restored, so the insets are measured again then.
            if (auto const appWindow = GetAppWindow())
            {
                m_insetsAlive = std::make_shared<bool>(true);
                // AppWindow does not support the weak reference that auto_revoke requires.
                m_appWindowChanged = appWindow.Changed(
                    [this, alive = m_insetsAlive](wuw::AppWindow const&, wuw::AppWindowChangedEventArgs const& args)
                    {
                        // A restore from minimized is a size change, raised before the insets
                        // have their final values.
                        if (*alive && (args.DidSizeChange() || args.DidPresenterChange() || args.DidVisibilityChange()))
                        {
                            QueueTitleBarInsetsUpdate();
                        }
                    });
                m_appWindowChangedSource = appWindow;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    HRESULT WindowChrome::InitializeAppearance(WindowChromeElements const& elements, MidiAppSettings& settings) noexcept
    {
        RETURN_HR_IF(E_INVALIDARG, !elements.Window || !elements.Root);
        Shutdown();
        m_appearanceOnly = true;
        m_windowForHandle = {};
        m_elements = elements;
        m_settings = &settings;
        auto const hr = TryApplyTheme();
        if (FAILED(hr))
        {
            Shutdown();
        }
        return hr;
    }

    void WindowChrome::ApplyTheme() noexcept
    {
        LOG_IF_FAILED(TryApplyTheme());
    }

    HRESULT WindowChrome::TryApplyTheme() noexcept
    {
        try
        {
            if (m_settings == nullptr || m_elements.Root == nullptr)
            {
                return S_OK;
            }

            auto const theme = m_settings->Theme();

            auto const requested =
                theme == AppTheme::Light ? wux::ElementTheme::Light :
                theme == AppTheme::Dark ? wux::ElementTheme::Dark :
                wux::ElementTheme::Default;

            m_elements.Root.RequestedTheme(requested);

            if (!m_appearanceOnly)
            {
                ApplyTitleBarColors();
            }
            return TryApplyBackdrop();
        }
        CATCH_RETURN();
    }

    void WindowChrome::ApplyBackdrop() noexcept
    {
        LOG_IF_FAILED(TryApplyBackdrop());
    }

    HRESULT WindowChrome::TryApplyBackdrop() noexcept
    {
        try
        {
            if (m_settings == nullptr)
            {
                return S_OK;
            }

            auto const backdrop = m_settings->Backdrop();

            // Rebuilding the material tears it down and flickers. Only do it when it changes.
            if (!m_backdropApplied || m_appliedBackdrop != backdrop)
            {
                m_backdropApplied = false;
                RETURN_IF_FAILED(ReleaseBackdropControllers());

                auto const target =
                    m_elements.Window.try_as<winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop>();

                RETURN_HR_IF(E_NOINTERFACE, m_appearanceOnly && backdrop != WindowBackdrop::Solid && !target);
                if (target != nullptr)
                {
                    if (m_backdropConfiguration == nullptr)
                    {
                        m_backdropConfiguration = backdrops::SystemBackdropConfiguration{};
                        m_backdropConfiguration.IsInputActive(true);

                        // the material dims when the window is not the active one
                        m_activated = m_elements.Window.Activated(winrt::auto_revoke,
                            [configuration = m_backdropConfiguration](auto&&, wux::WindowActivatedEventArgs const& args)
                            {
                                try
                                {
                                    configuration.IsInputActive(args.WindowActivationState() != wux::WindowActivationState::Deactivated);
                                }
                                CATCH_LOG();
                            });
                    }

                    switch (backdrop)
                    {
                    case WindowBackdrop::Mica:
                        if (backdrops::MicaController::IsSupported())
                        {
                            // Keep the controller's default Mica Base material.
                            m_micaController = backdrops::MicaController{};
                            m_micaController.SetSystemBackdropConfiguration(m_backdropConfiguration);
                            m_micaController.AddSystemBackdropTarget(target);
                        }
                        break;

                    case WindowBackdrop::Acrylic:
                        if (backdrops::DesktopAcrylicController::IsSupported())
                        {
                            m_acrylicController = backdrops::DesktopAcrylicController{};
                            m_acrylicController.SetSystemBackdropConfiguration(m_backdropConfiguration);
                            m_acrylicController.AddSystemBackdropTarget(target);
                        }
                        break;

                    default:
                        break;
                    }
                }

                m_appliedBackdrop = backdrop;
                m_backdropApplied = true;
            }

            if (m_backdropConfiguration && m_elements.Root)
            {
                m_backdropConfiguration.Theme(m_elements.Root.ActualTheme() == wux::ElementTheme::Dark
                    ? backdrops::SystemBackdropTheme::Dark
                    : backdrops::SystemBackdropTheme::Light);
            }

            // a system material only shows if the window is not painting over it
            if (m_elements.Fill != nullptr)
            {
                m_elements.Fill.Visibility(backdrop == WindowBackdrop::Solid || (m_appearanceOnly && !m_micaController && !m_acrylicController)
                    ? wux::Visibility::Visible
                    : wux::Visibility::Collapsed);
            }

            return TryApplyBackgroundColor();
        }
        CATCH_RETURN();
    }

    void WindowChrome::ApplyBackgroundColor() noexcept
    {
        LOG_IF_FAILED(TryApplyBackgroundColor());
    }

    HRESULT WindowChrome::TryApplyBackgroundColor() noexcept
    {
        try
        {
            if (m_settings == nullptr)
            {
                return S_OK;
            }

            auto const useCustom = m_settings->UseCustomBackgroundColor();
            auto const color = ColorFromArgb(m_settings->BackgroundColorArgb());

            // Lists and the other pop-ups that can't take the menus' backdrop are filled to match
            // the menus over this color.
            if (!m_appearanceOnly)
            {
                SetPopupWindowColor(useCustom, m_settings->BackgroundColorArgb(), m_settings->Backdrop() != WindowBackdrop::Solid);
            }

            // Solid has no material to tint, so the color goes on a layer of its own. Mica and
            // Acrylic take it as the material's tint instead, which keeps their texture.
            auto const showTint = useCustom && (m_settings->Backdrop() == WindowBackdrop::Solid ||
                (m_appearanceOnly && !m_micaController && !m_acrylicController));

            if (m_elements.Tint != nullptr)
            {
                if (showTint)
                {
                    m_elements.Tint.Background(wux::Media::SolidColorBrush{ color });
                }

                m_elements.Tint.Visibility(showTint ? wux::Visibility::Visible : wux::Visibility::Collapsed);
            }

            if (m_micaController != nullptr)
            {
                if (useCustom)
                {
                    m_micaController.TintColor(color);
                    m_micaController.FallbackColor(color);
                }
                else
                {
                    m_micaController.ResetProperties();
                }
            }

            if (m_acrylicController != nullptr)
            {
                if (useCustom)
                {
                    m_acrylicController.TintColor(color);
                    m_acrylicController.FallbackColor(color);
                }
                else
                {
                    m_acrylicController.ResetProperties();
                }
            }
            return S_OK;
        }
        CATCH_RETURN();
    }

    HRESULT WindowChrome::ReleaseBackdropControllers() noexcept
    {
        try
        {
            if (m_micaController)
            {
                m_micaController.Close();
                m_micaController = nullptr;
            }
            if (m_acrylicController)
            {
                m_acrylicController.Close();
                m_acrylicController = nullptr;
            }
            return S_OK;
        }
        CATCH_RETURN();
    }

    void WindowChrome::Shutdown() noexcept
    {
        if (m_insetsAlive)
        {
            *m_insetsAlive = false;
            m_insetsAlive.reset();
        }
        m_titleBarInsetsUpdateQueued = false;
        if (m_appWindowChangedSource)
        {
            m_appWindowChangedSource.Changed(m_appWindowChanged);
            m_appWindowChangedSource = nullptr;
            m_appWindowChanged = {};
        }
        m_activated.revoke();
        LOG_IF_FAILED(ReleaseBackdropControllers());
        m_backdropConfiguration = nullptr;
        m_backdropApplied = false;
        m_settings = nullptr;
        m_elements = {};
    }

    void WindowChrome::ApplyTitleBarColors() noexcept
    {
        try
        {
            auto appWindow = GetAppWindow();

            if (appWindow == nullptr || m_elements.Root == nullptr)
            {
                return;
            }

            auto titleBar = appWindow.TitleBar();

            auto const transparent = winrt::Windows::UI::Colors::Transparent();

            titleBar.ButtonBackgroundColor(transparent);
            titleBar.ButtonInactiveBackgroundColor(transparent);

            auto const dark = (m_elements.Root.ActualTheme() == wux::ElementTheme::Dark);

            auto const foreground = dark ? winrt::Windows::UI::Colors::White() : winrt::Windows::UI::Colors::Black();

            titleBar.ButtonForegroundColor(foreground);
            titleBar.ButtonHoverForegroundColor(foreground);
            titleBar.ButtonPressedForegroundColor(foreground);
            titleBar.ButtonInactiveForegroundColor(
                dark ? winrt::Windows::UI::Colors::Gray() : winrt::Windows::UI::Colors::DimGray());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void WindowChrome::UpdateTitleBarInsets() noexcept
    {
        try
        {
            auto appWindow = GetAppWindow();

            if (appWindow == nullptr || m_elements.LeftInset == nullptr || m_elements.RightInset == nullptr)
            {
                return;
            }

            // Minimized or hidden, the window has no caption buttons to make room for, and the
            // insets read then would leave none once it is back.
            if (auto const handle = WindowHandle();
                handle == nullptr || ::IsIconic(handle) || !::IsWindowVisible(handle))
            {
                return;
            }

            auto const titleBar = appWindow.TitleBar();

            auto const leftInset = titleBar.LeftInset();
            auto const rightInset = titleBar.RightInset();

            // seen part way through restoring a minimized window
            if (leftInset < 0 || rightInset < 0)
            {
                return;
            }

            auto scale = 1.0;

            if (m_elements.Root != nullptr)
            {
                if (auto const xamlRoot = m_elements.Root.XamlRoot())
                {
                    scale = xamlRoot.RasterizationScale();
                }
            }

            if (scale <= 0.0)
            {
                scale = 1.0;
            }

            // insets are physical pixels; XAML columns are in DIPs
            m_elements.LeftInset.Width(wux::GridLength{ leftInset / scale, wux::GridUnitType::Pixel });
            m_elements.RightInset.Width(wux::GridLength{ rightInset / scale, wux::GridUnitType::Pixel });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void WindowChrome::QueueTitleBarInsetsUpdate() noexcept
    {
        try
        {
            if (!m_insetsAlive || m_titleBarInsetsUpdateQueued || m_elements.Window == nullptr)
            {
                return;
            }

            auto const queue = m_elements.Window.DispatcherQueue();

            if (queue == nullptr)
            {
                return;
            }

            m_titleBarInsetsUpdateQueued = queue.TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [this, alive = m_insetsAlive]()
                {
                    if (*alive)
                    {
                        m_titleBarInsetsUpdateQueued = false;
                        UpdateTitleBarInsets();
                    }
                });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void WindowChrome::ApplyAlwaysOnTop() noexcept
    {
        try
        {
            auto appWindow = GetAppWindow();

            if (appWindow == nullptr || m_settings == nullptr)
            {
                return;
            }

            if (auto presenter = appWindow.Presenter().try_as<wuw::OverlappedPresenter>())
            {
                presenter.IsAlwaysOnTop(m_settings->AlwaysOnTop());
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void WindowChrome::SetWindowIconFromResource(uint16_t resourceId) noexcept
    {
        try
        {
            if (m_elements.Window == nullptr)
            {
                return;
            }

            HWND handle{ nullptr };

            if (auto const native = m_elements.Window.try_as<::IWindowNative>())
            {
                LOG_IF_FAILED(native->get_WindowHandle(&handle));
            }

            if (handle == nullptr)
            {
                return;
            }

            auto const instance = reinterpret_cast<HINSTANCE>(&__ImageBase);

            // load each size separately: letting Windows stretch one bitmap is what makes small
            // icons look muddy
            m_largeIcon = static_cast<HICON>(::LoadImageW(instance, MAKEINTRESOURCEW(resourceId),
                IMAGE_ICON, ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));

            m_smallIcon = static_cast<HICON>(::LoadImageW(instance, MAKEINTRESOURCEW(resourceId),
                IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

            if (m_largeIcon != nullptr)
            {
                ::SendMessageW(handle, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(m_largeIcon));
            }

            if (m_smallIcon != nullptr)
            {
                ::SendMessageW(handle, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(m_smallIcon));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void WindowChrome::RestorePlacement(
        wux::Window const& window,
        MidiAppSettings const& settings,
        int32_t defaultWidth,
        int32_t defaultHeight) noexcept
    {
        RestorePlacement(window, settings.WindowPlacement(), defaultWidth, defaultHeight);
    }

    void WindowChrome::RestorePlacement(
        wux::Window const& window,
        WindowPlacementInfo const& saved,
        int32_t defaultWidth,
        int32_t defaultHeight) noexcept
    {
        try
        {
            if (window == nullptr)
            {
                return;
            }

            auto appWindow = window.AppWindow();

            if (appWindow == nullptr)
            {
                return;
            }

            winrt::Windows::Graphics::RectInt32 bounds{ saved.X, saved.Y, saved.Width, saved.Height };

            if (!saved.Valid)
            {
                // The defaults are effective pixels and AppWindow works in physical pixels.
                auto scale = 1.0;
                HWND handle{ nullptr };

                if (auto const native = window.try_as<::IWindowNative>();
                    native != nullptr && SUCCEEDED(native->get_WindowHandle(&handle)) && handle != nullptr)
                {
                    if (auto const dpi = ::GetDpiForWindow(handle); dpi != 0)
                    {
                        scale = static_cast<double>(dpi) / USER_DEFAULT_SCREEN_DPI;
                    }
                }

                auto const position = appWindow.Position();

                bounds = winrt::Windows::Graphics::RectInt32{
                    position.X,
                    position.Y,
                    static_cast<int32_t>(defaultWidth * scale + 0.5),
                    static_cast<int32_t>(defaultHeight * scale + 0.5) };
            }

            // The saved monitor may be gone or smaller now, and a scaled default can be bigger
            // than a small display, so pull the window onto a display that actually exists.
            auto const display = wuw::DisplayArea::GetFromRect(bounds, wuw::DisplayAreaFallback::Nearest);

            if (display != nullptr)
            {
                auto const work = display.WorkArea();

                bounds.Width = std::min(bounds.Width, work.Width);
                bounds.Height = std::min(bounds.Height, work.Height);
                bounds.X = std::clamp(bounds.X, work.X, work.X + work.Width - bounds.Width);
                bounds.Y = std::clamp(bounds.Y, work.Y, work.Y + work.Height - bounds.Height);
            }

            MoveAndResizeOnMonitor(appWindow, bounds);

            if (saved.Valid && saved.Maximized)
            {
                if (auto presenter = appWindow.Presenter().try_as<wuw::OverlappedPresenter>())
                {
                    presenter.Maximize();
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void WindowChrome::MoveAndResizeOnMonitor(
        wuw::AppWindow const& appWindow,
        winrt::Windows::Graphics::RectInt32 const& bounds) noexcept
    {
        try
        {
            if (appWindow == nullptr)
            {
                return;
            }

            auto const current = wuw::DisplayArea::GetFromWindowId(appWindow.Id(), wuw::DisplayAreaFallback::Nearest);
            auto const target = wuw::DisplayArea::GetFromRect(bounds, wuw::DisplayAreaFallback::Nearest);

            // A window that crosses to a monitor with a different scale is rescaled by Windows,
            // which would turn a size saved on that monitor into the wrong one. So it crosses
            // while it is small, entirely inside the saved bounds, and is sized once it's there.
            if (current != nullptr && target != nullptr && current.DisplayId().Value != target.DisplayId().Value)
            {
                constexpr int32_t crossingSize = 200;

                appWindow.MoveAndResize(winrt::Windows::Graphics::RectInt32{
                    bounds.X,
                    bounds.Y,
                    (std::min)(bounds.Width, crossingSize),
                    (std::min)(bounds.Height, crossingSize) });
            }

            appWindow.MoveAndResize(bounds);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    WindowPlacementInfo WindowChrome::CapturePlacement(wux::Window const& window) noexcept
    {
        WindowPlacementInfo info{};

        try
        {
            if (window == nullptr)
            {
                return info;
            }

            HWND handle{ nullptr };

            if (auto const native = window.try_as<::IWindowNative>())
            {
                LOG_IF_FAILED(native->get_WindowHandle(&handle));
            }

            if (handle == nullptr)
            {
                return info;
            }

            WINDOWPLACEMENT placement{};
            placement.length = sizeof(placement);

            if (!::GetWindowPlacement(handle, &placement))
            {
                return info;
            }

            // restore bounds, so a maximized window still reopens at its previous size
            info.X = placement.rcNormalPosition.left;
            info.Y = placement.rcNormalPosition.top;
            info.Width = placement.rcNormalPosition.right - placement.rcNormalPosition.left;
            info.Height = placement.rcNormalPosition.bottom - placement.rcNormalPosition.top;
            info.Maximized = placement.showCmd == SW_SHOWMAXIMIZED;
            info.Valid = true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return info;
    }

    void WindowChrome::SavePlacement() noexcept
    {
        try
        {
            if (m_settings == nullptr || m_elements.Window == nullptr)
            {
                return;
            }

            auto const info = CapturePlacement(m_elements.Window);

            if (info.Valid)
            {
                m_settings->WindowPlacement(info);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
