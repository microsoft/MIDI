// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A window's appearance: the title bar's height and fonts, our own caption buttons (minimize,
// maximize, close), and the backdrop behind the dock area that shows through the gap between
// panes. See HostWindow.h.

#include "pch.h"
#include "HostWindow.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockTrace.h"
#include "BackdropPicture.h"

#include <mutex>
#include <set>
#include <shlobj.h>
#include <winrt/Microsoft.UI.Composition.SystemBackdrops.h>
#include <wincodec.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Storage.Streams.h>

#pragma comment(lib, "windowscodecs.lib")

namespace docking::ui
{
    namespace
    {
        // ---- the picture backdrop: decoded small, blurred once on a worker thread, and cached, so
        // it costs nothing while the app runs (a busy app shouldn't blur every frame).

        struct Pixels
        {
            uint32_t width = 0;
            uint32_t height = 0;
            std::vector<uint8_t> bgra;  // premultiplied, as WriteableBitmap wants
        };

        // A tile smaller than this is repeated within itself first (RepeatTile).
        constexpr uint32_t MinTileSide = 256;

        // `fill` set: the middle of the picture with the window's shape, at the target's size and
        // blur. Otherwise the whole picture at up to BackdropPictureSide.
        std::shared_ptr<Pixels const> Decode(_In_ std::wstring const& path, _In_ double blur, _In_ bool tile, _In_ FillTarget const& fill)
        {
            HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto uninit = wil::scope_exit([&] { if (SUCCEEDED(init)) CoUninitialize(); });

            try
            {
                auto factory = wil::CoCreateInstance<IWICImagingFactory>(CLSID_WICImagingFactory);
                wil::com_ptr<IWICBitmapDecoder> decoder;
                THROW_IF_FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder));
                wil::com_ptr<IWICBitmapFrameDecode> frame;
                THROW_IF_FAILED(decoder->GetFrame(0, &frame));
                UINT w = 0;
                UINT h = 0;
                THROW_IF_FAILED(frame->GetSize(&w, &h));

                if (w == 0 || h == 0)
                {
                    return nullptr;
                }

                auto pixels = std::make_shared<Pixels>();
                wil::com_ptr<IWICBitmapSource> source = frame;

                if (!fill.IsEmpty())
                {
                    auto crop = CoverCrop(w, h, fill.width, fill.height);
                    WICRect rect{ static_cast<INT>(crop.x), static_cast<INT>(crop.y), static_cast<INT>(crop.width), static_cast<INT>(crop.height) };
                    wil::com_ptr<IWICBitmapClipper> clipper;
                    THROW_IF_FAILED(factory->CreateBitmapClipper(&clipper));
                    THROW_IF_FAILED(clipper->Initialize(frame.get(), &rect));
                    source = clipper;
                    pixels->width = fill.width;
                    pixels->height = fill.height;
                }
                else
                {
                    double scale = std::min(1.0, static_cast<double>(BackdropPictureSide) / std::max(w, h));
                    pixels->width = std::max(1u, static_cast<uint32_t>(std::lround(w * scale)));
                    pixels->height = std::max(1u, static_cast<uint32_t>(std::lround(h * scale)));
                }

                wil::com_ptr<IWICBitmapScaler> scaler;
                THROW_IF_FAILED(factory->CreateBitmapScaler(&scaler));
                THROW_IF_FAILED(scaler->Initialize(source.get(), pixels->width, pixels->height, WICBitmapInterpolationModeFant));
                wil::com_ptr<IWICFormatConverter> converter;
                THROW_IF_FAILED(factory->CreateFormatConverter(&converter));
                THROW_IF_FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
                pixels->bgra.resize(static_cast<size_t>(pixels->width) * pixels->height * 4);
                THROW_IF_FAILED(converter->CopyPixels(nullptr, pixels->width * 4, static_cast<UINT>(pixels->bgra.size()), pixels->bgra.data()));

                if (tile)
                {
                    // A tile shows a pixel per epx, and its edges blur into each other so the
                    // tiles meet without seams.
                    RepeatTile(pixels->bgra, pixels->width, pixels->height, MinTileSide);
                    BoxBlur(pixels->bgra, pixels->width, pixels->height, static_cast<int>(std::lround(blur)), true);
                    return pixels;
                }

                if (!fill.IsEmpty())
                {
                    BoxBlur(pixels->bgra, pixels->width, pixels->height, fill.blurRadius, false);
                    return pixels;
                }

                // Fit and Center: the picture fits a window about 1600 epx across, so a pixel here
                // is about 1600 / 640 epx there.
                BoxBlur(pixels->bgra, pixels->width, pixels->height, static_cast<int>(std::lround(blur * std::max(pixels->width, pixels->height) / 1600.0)), false);
                return pixels;
            }
            catch (...)
            {
                Trace(L"backdrop picture couldn't be read: " + path);
                return nullptr;
            }
        }

        std::shared_ptr<Pixels const> BlurredPicture(_In_ std::wstring const& path, _In_ double blur, _In_ bool tile, _In_ FillTarget const& fill)
        {
            static std::mutex lock;
            static std::map<std::wstring, std::shared_ptr<Pixels const>> cache;

            std::error_code ec;
            auto stamp = std::filesystem::last_write_time(path, ec).time_since_epoch().count();
            std::wstring key = std::format(L"{}|{}|{}|{}|{}x{}|{}", path, blur, stamp, tile, fill.width, fill.height, fill.blurRadius);

            {
                std::lock_guard guard(lock);

                if (auto found = cache.find(key); found != cache.end())
                {
                    return found->second;
                }
            }

            auto pixels = Decode(path, blur, tile, fill);
            std::lock_guard guard(lock);

            // Every window has its own Fill picture, and each is kept so another window of the same
            // shape (or this one sized back) shows it at once.
            if (cache.size() > 24)
            {
                cache.clear();
            }

            cache.insert_or_assign(key, pixels);
            return pixels;
        }

        // An ImageBrush can't repeat, so tiles are Images on a canvas, as many as cover it; a resize
        // adds or removes Images, all sharing one bitmap, and never blurs again.
        controls::Canvas TileCanvas(_In_ media::Imaging::WriteableBitmap const& bitmap, _In_ double tileWidth, _In_ double tileHeight)
        {
            controls::Canvas canvas;
            media::RectangleGeometry clip;
            canvas.Clip(clip);
            canvas.SizeChanged([bitmap, tileWidth, tileHeight, clip](foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args)
                {
                    auto area = args.NewSize();
                    clip.Rect({ 0, 0, area.Width, area.Height });
                    auto grid = TilesFor(area.Width, area.Height, tileWidth, tileHeight);
                    auto children = sender.as<controls::Canvas>().Children();
                    auto wanted = static_cast<uint32_t>(grid.columns * grid.rows);

                    while (children.Size() > wanted)
                    {
                        children.RemoveAtEnd();
                    }

                    while (children.Size() < wanted)
                    {
                        controls::Image image;
                        image.Source(bitmap);
                        image.Stretch(media::Stretch::Fill);
                        image.Width(tileWidth);
                        image.Height(tileHeight);
                        children.Append(image);
                    }

                    for (uint32_t i = 0; i < wanted; i++)
                    {
                        auto image = children.GetAt(i);
                        controls::Canvas::SetLeft(image, (i % static_cast<uint32_t>(grid.columns)) * tileWidth);
                        controls::Canvas::SetTop(image, (i / static_cast<uint32_t>(grid.columns)) * tileHeight);
                    }
                });
            return canvas;
        }

        void ShowPicture(_In_ controls::Grid const& layer, _In_ Pixels const& pixels, _In_ PictureFit fit, _In_ double dimming)
        {
            media::Imaging::WriteableBitmap bitmap(static_cast<int32_t>(pixels.width), static_cast<int32_t>(pixels.height));
            auto buffer = bitmap.PixelBuffer();
            std::memcpy(buffer.data(), pixels.bgra.data(), std::min<size_t>(buffer.Capacity(), pixels.bgra.size()));
            bitmap.Invalidate();

            if (fit == PictureFit::Tile)
            {
                layer.Children().Append(TileCanvas(bitmap, pixels.width, pixels.height));
            }
            else
            {
                media::ImageBrush brush;
                brush.ImageSource(bitmap);
                brush.Stretch(fit == PictureFit::Fit ? media::Stretch::Uniform : fit == PictureFit::Center ? media::Stretch::None : media::Stretch::UniformToFill);
                controls::Border picture;
                picture.Background(brush);
                layer.Children().Append(picture);
            }

            // Dimmed toward the theme background, so the gap never fights with the panes.
            xshapes::Rectangle dim;
            dim.Style(DockStyle(L"DockBackdropDim"));
            dim.Opacity(dimming);
            layer.Children().Append(dim);
        }

        // Several windows apply the same backdrop; each problem is reported once.
        void ReportOnce(_In_ std::wstring const& text)
        {
            static std::set<std::wstring> reported;

            if (reported.insert(text).second)
            {
                ReportResourceError(text);
            }
        }

        // The desktop wallpaper: the file Windows names, or the copy it keeps for a slideshow or Spotlight.
        std::wstring WallpaperPath()
        {
            wchar_t path[MAX_PATH]{};
            std::error_code ec;

            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0] && std::filesystem::exists(path, ec))
            {
                return path;
            }

            wchar_t* roaming = nullptr;
            std::wstring result;

            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
            {
                auto copy = std::filesystem::path(roaming) / L"Microsoft" / L"Windows" / L"Themes" / L"TranscodedWallpaper";

                if (std::filesystem::exists(copy, ec))
                {
                    result = copy.wstring();
                }
            }

            CoTaskMemFree(roaming);
            return result;
        }

        winrt::fire_and_forget LoadPicture(_In_ winrt::weak_ref<controls::Grid> weak, _In_ winrt::Microsoft::UI::Dispatching::DispatcherQueue queue, _In_ Backdrop backdrop, _In_ FillTarget fill, _In_ std::wstring token)
        {
            co_await winrt::resume_background();
            auto pixels = BlurredPicture(backdrop.picture, backdrop.blur, backdrop.fit == PictureFit::Tile, fill);

            queue.TryEnqueue([weak, pixels, backdrop, token]
                {
                    auto layer = weak.get();

                    // Only if the settings haven't changed since.
                    if (!layer || winrt::unbox_value_or<winrt::hstring>(layer.Tag(), L"") != token)
                    {
                        return;
                    }

                    if (pixels)
                    {
                        // The picture it replaces stays until now, so a resize never flashes.
                        layer.Children().Clear();
                        ShowPicture(layer, *pixels, backdrop.fit, backdrop.dimming);
                        return;
                    }

                    // A picture that can't be read falls back to a color you can see is not the theme's.
                    ReportOnce(L"The backdrop picture couldn't be read: " + backdrop.picture + L". Showing a plain color instead.");
                    layer.Background(media::SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(0xFF, 0x2A, 0x24, 0x40)));
                });
        }

        uiwin::OverlappedPresenter Presenter(_In_ uiwin::AppWindow const& window)
        {
            return window.Presenter().try_as<uiwin::OverlappedPresenter>();
        }

        media::SolidColorBrush Brush(_In_ uint8_t a, _In_ uint8_t r, _In_ uint8_t g, _In_ uint8_t b)
        {
            return media::SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(a, r, g, b));
        }

        controls::Button CaptionButton(_In_ wchar_t const* glyph, _In_ std::wstring const& name, _In_ bool close)
        {
            controls::Button button;
            button.Style(DockStyle(L"DockCaptionButton"));
            button.Content(MakeIcon(glyph, 10));
            automation::AutomationProperties::SetName(button, name);
            controls::ToolTipService::SetToolTip(button, winrt::box_value(name));

            // Hover and press look like Windows' own: a soft gray, or red for Close.
            auto resources = button.Resources();
            auto clear = Brush(0, 0, 0, 0);
            auto put = [&](wchar_t const* key, media::Brush const& value) { resources.Insert(winrt::box_value(key), value); };
            put(L"ButtonBackground", clear);
            put(L"ButtonBorderBrush", clear);
            put(L"ButtonBorderBrushPointerOver", clear);
            put(L"ButtonBorderBrushPressed", clear);
            put(L"ButtonBackgroundPointerOver", close ? Brush(0xFF, 0xC4, 0x2B, 0x1C) : Brush(0x33, 0x80, 0x80, 0x80));
            put(L"ButtonBackgroundPressed", close ? Brush(0xE6, 0xC4, 0x2B, 0x1C) : Brush(0x22, 0x80, 0x80, 0x80));

            if (close)
            {
                put(L"ButtonForegroundPointerOver", Brush(0xFF, 0xFF, 0xFF, 0xFF));
                put(L"ButtonForegroundPressed", Brush(0xFF, 0xFF, 0xFF, 0xFF));
            }

            return button;
        }
    }

    void HostWindow::MakeCaptionButtons()
    {
        m_captionButtons = controls::StackPanel();
        m_captionButtons.Orientation(controls::Orientation::Horizontal);
        controls::Grid::SetColumn(m_captionButtons, 5);

        m_minButton = CaptionButton(L"\uE921", text::Get(L"CaptionMinimize"), false);
        m_minButton.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                if (auto presenter = Presenter(m_appWindow))
                {
                    presenter.Minimize();
                }
            });

        // Windows handles a click here itself (it's a non-client Maximize region); Click only comes
        // if that region isn't in place, and then does the same thing.
        m_maxButton = CaptionButton(L"\uE922", text::Get(L"CaptionMaximize"), false);
        m_maxButton.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                if (auto presenter = Presenter(m_appWindow))
                {
                    presenter.State() == uiwin::OverlappedPresenterState::Maximized ? presenter.Restore() : presenter.Maximize();
                }
            });

        m_closeButton = CaptionButton(L"\uE8BB", text::Get(L"CaptionClose"), true);
        m_closeButton.Click([this, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive) return;
                // The same path as Alt+F4, so a floating window closes the way the layout says.
                PostMessageW(m_hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
            });

        m_captionButtons.Children().Append(m_minButton);
        m_captionButtons.Children().Append(m_maxButton);
        m_captionButtons.Children().Append(m_closeButton);
        m_titleBar.Children().Append(m_captionButtons);

        m_titleBar.SizeChanged([this, alive = m_alive](auto&&, auto&&)
            {
                if (*alive) Guarded(L"caption regions", [&] { UpdateCaptionRegions(); });
            });
        auto once = std::make_shared<bool>(false);
        m_root.Loaded([this, once, alive = m_alive](auto&&, auto&&)
            {
                if (!*alive || *once || !m_maxButton)
                {
                    return;
                }

                *once = true;
                Guarded(L"caption setup", [&]
                    {
                        UpdateCaptionRegions();
                        m_rootChangedEvent = m_root.XamlRoot().Changed(winrt::auto_revoke, [this, alive = m_alive](auto&&, auto&&)
                            {
                                if (!*alive) return;
                                // Moved to a monitor with another scale: the title text is snapped again.
                                Guarded(L"caption regions", [&] { UpdateCaptionRegions(); FitTitleContent(m_manager->ShownAppearance(), m_manager->Sizes()); });
                            });

                        // The maximize button is non-client, so WinUI doesn't see the pointer over it;
                        // its hover and press looks follow Windows' non-client pointer events instead.
                        auto source = winrt::Microsoft::UI::Input::InputNonClientPointerSource::GetForWindowId(m_appWindow.Id());
                        winrt::weak_ref<controls::Button> weak = m_maxButton;
                        auto look = [weak](winrt::Microsoft::UI::Input::NonClientPointerEventArgs const& args, wchar_t const* state)
                        {
                            if (auto button = weak.get(); button && args.RegionKind() == winrt::Microsoft::UI::Input::NonClientRegionKind::Maximize)
                            {
                                xaml::VisualStateManager::GoToState(button, state, false);
                            }
                        };
                        source.PointerEntered([look](auto&&, auto const& args) { look(args, L"PointerOver"); });
                        source.PointerExited([look](auto&&, auto const& args) { look(args, L"Normal"); });
                        source.PointerPressed([look](auto&&, auto const& args) { look(args, L"Pressed"); });
                        source.PointerReleased([look](auto&&, auto const& args) { look(args, L"PointerOver"); });
                    });
            });
    }

    void HostWindow::UpdateCaptionRegions()
    {
        if (!m_maxButton || !m_maxButton.XamlRoot() || m_maxButton.ActualWidth() <= 0)
        {
            return;
        }

        // In the client area's physical pixels. Windows answers WM_NCHITTEST with HTMAXBUTTON here,
        // which is what shows the Snap layouts flyout on Windows 11.
        double scale = m_maxButton.XamlRoot().RasterizationScale();
        auto bounds = m_maxButton.TransformToVisual(nullptr).TransformBounds(foundation::Rect{ 0, 0, static_cast<float>(m_maxButton.ActualWidth()), static_cast<float>(m_maxButton.ActualHeight()) });
        winrt::Windows::Graphics::RectInt32 rect{
            static_cast<int32_t>(std::lround(bounds.X * scale)),
            static_cast<int32_t>(std::lround(bounds.Y * scale)),
            static_cast<int32_t>(std::lround(bounds.Width * scale)),
            static_cast<int32_t>(std::lround(bounds.Height * scale)),
        };
        auto source = winrt::Microsoft::UI::Input::InputNonClientPointerSource::GetForWindowId(m_appWindow.Id());
        source.SetRegionRects(winrt::Microsoft::UI::Input::NonClientRegionKind::Maximize, { rect });
    }

    void HostWindow::UpdateMaximizeGlyph()
    {
        UpdateNamePlateCorner();
        if (!m_maxButton)
        {
            return;
        }

        auto presenter = Presenter(m_appWindow);
        bool maximized = presenter && presenter.State() == uiwin::OverlappedPresenterState::Maximized;
        m_maxButton.Content(MakeIcon(maximized ? L"\uE923" : L"\uE922", 10));
        std::wstring maxName = maximized ? text::Get(L"CaptionRestore") : text::Get(L"CaptionMaximize");
        automation::AutomationProperties::SetName(m_maxButton, maxName);
        controls::ToolTipService::SetToolTip(m_maxButton, winrt::box_value(maxName));
    }

    // DockOptions::mainTitleNamePlate: the plate is shaped like a tab. Its top-right corner, where the
    // menus start, curves like the window's own top-left corner, and is square whenever the window's
    // corners are: maximized, full screen (not an overlapped presenter), and before Windows 11.
    void HostWindow::UpdateNamePlateCorner() noexcept
    {
        try
        {
            if (!m_namePlate)
            {
                return;
            }

            auto const visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(m_namePlate);
            static bool const roundedWindows = winrt::Windows::Foundation::Metadata::ApiInformation::IsApiContractPresent(
                L"Windows.Foundation.UniversalApiContract", 14);
            auto const presenter = Presenter(m_appWindow);
            if (!roundedWindows || !presenter || presenter.State() == uiwin::OverlappedPresenterState::Maximized)
            {
                visual.Clip(nullptr);
                return;
            }

            // Like RoundCorners, use an antialiased composition clip rather than Border's
            // pixel-snapped corners. Extend its other three corners outside the plate.
            auto const compositor = visual.Compositor();
            auto const geometry = compositor.CreateRoundedRectangleGeometry();
            auto const radius = static_cast<float>(NamePlateCurve);
            geometry.CornerRadius({ radius, radius });
            geometry.Offset({ -radius, 0 });
            geometry.Size({ static_cast<float>(m_namePlate.ActualWidth()) + radius,
                static_cast<float>(m_namePlate.ActualHeight()) + radius });
            visual.Clip(compositor.CreateGeometricClip(geometry));
        }
        CATCH_LOG();
    }

    _Use_decl_annotations_
    void HostWindow::ApplyAppearance(Appearance const& appearance, DensitySizes const& sizes)
    {
        auto font = appearance.Resolve(FontPlace::TitleBars);
        m_titleRow.Height(xaml::GridLengthHelper::FromPixels(sizes.titleBarHeight));
        m_title.FontSize(font.size);
        m_title.FontFamily(media::FontFamily(font.family));
        m_icon.FontSize(std::clamp(font.size + 2, 10.0, 16.0));

        double buttonHeight = std::max(16.0, sizes.titleBarHeight - 4);
        m_pin.Height(buttonHeight);
        m_lock.Height(buttonHeight);
        m_paneMenu.Height(buttonHeight);

        for (auto const& button : { m_minButton, m_maxButton, m_closeButton })
        {
            if (button)
            {
                button.Width(sizes.captionButtonWidth);
            }
        }

        FitTitleContent(appearance, sizes);
        UpdateMaximizeGlyph();
        if (!m_applicationAppearance) ApplyBackdrop(appearance.backdrop);
        UpdateCaptionRegions();
    }

    _Use_decl_annotations_
    void HostWindow::ApplyBackdrop(Backdrop const& requested)
    {
        Backdrop backdrop = requested;

        // High contrast: the system's window color, whatever was chosen.
        if (winrt::Windows::UI::ViewManagement::AccessibilitySettings().HighContrast())
        {
            backdrop.kind = BackdropKind::Theme;
        }

        // No picture chosen: the desktop wallpaper. None at all: a plain color that's visibly not
        // the theme's, and the reason in the app's error log.
        if (backdrop.kind == BackdropKind::Picture && backdrop.picture.empty())
        {
            backdrop.picture = WallpaperPath();

            if (backdrop.picture.empty())
            {
                ReportOnce(L"The Picture backdrop has no picture, and no desktop wallpaper was found. Showing a plain color instead.");
                backdrop.kind = BackdropKind::Color;
                backdrop.color = 0xFF2A2440;
            }
        }

        BackdropKind material = (backdrop.kind == BackdropKind::Mica || backdrop.kind == BackdropKind::Acrylic) ? backdrop.kind : BackdropKind::Theme;

        if (material != m_material)
        {
            m_material = material;
            // Mica Alt shows more of the wallpaper's color than Mica; Acrylic shows what's behind the
            // window, blurred. The title bar shows either one too (the window's root is left clear);
            // pane groups stay opaque.
            media::SystemBackdrop system{ nullptr };

            if (material == BackdropKind::Mica)
            {
                media::MicaBackdrop mica;
                mica.Kind(winrt::Microsoft::UI::Composition::SystemBackdrops::MicaKind::BaseAlt);
                system = mica;
            }
            else if (material == BackdropKind::Acrylic)
            {
                system = media::DesktopAcrylicBackdrop();
            }

            bool clear = material != BackdropKind::Theme;
            m_window.SystemBackdrop(system);
            m_root.Style(DockStyle(clear ? L"DockWindowRootClear" : L"DockWindowRoot"));
            m_titleBar.Style(DockStyle(clear ? L"DockTitleBarClear" : L"DockTitleBar"));
        }

        std::wstring token = std::format(L"{}|{}|{}|{}|{}|{}", static_cast<int>(backdrop.kind), backdrop.color, backdrop.picture, static_cast<int>(backdrop.fit), backdrop.blur, backdrop.dimming);

        if (token == m_backdropPicture)
        {
            return;
        }

        m_backdropPicture = token;
        m_picture = backdrop;
        m_pictureToken = token;
        m_pictureTarget = {};
        m_backdrop.Tag(winrt::box_value(token));
        m_backdrop.Children().Clear();
        m_backdrop.ClearValue(controls::Panel::BackgroundProperty());
        m_backdrop.Style(DockStyle(L"DockBackdropTheme"));

        switch (backdrop.kind)
        {
        case BackdropKind::Color:
            m_backdrop.Background(Brush(static_cast<uint8_t>(backdrop.color >> 24), static_cast<uint8_t>(backdrop.color >> 16), static_cast<uint8_t>(backdrop.color >> 8), static_cast<uint8_t>(backdrop.color)));
            break;
        case BackdropKind::Mica:
        case BackdropKind::Acrylic:
            m_backdrop.Background(Brush(0, 0, 0, 0));
            break;
        case BackdropKind::Picture:
            // The theme color shows until the picture is ready, and stays if it can't be read.
            RequestPicture();
            break;
        default:
            break;
        }
    }

    void HostWindow::RequestPicture()
    {
        if (m_picture.kind != BackdropKind::Picture)
        {
            return;
        }

        if (m_picture.fit != PictureFit::Fill)
        {
            LoadPicture(winrt::make_weak(m_backdrop), m_window.DispatcherQueue(), m_picture, {}, m_pictureToken);
            return;
        }

        if (!m_pictureSizeHooked)
        {
            m_pictureSizeHooked = true;
            m_pictureTimer = m_window.DispatcherQueue().CreateTimer();
            m_pictureTimer.Interval(std::chrono::milliseconds(300));
            m_pictureTimer.IsRepeating(false);
            m_pictureTimer.Tick([this, alive = m_alive](auto&&, auto&&)
                {
                    if (*alive) Guarded(L"backdrop picture", [this] { RequestPicture(); });
                });
            m_pictureSizeChanged = m_backdrop.SizeChanged(winrt::auto_revoke, [this, alive = m_alive](auto&&, auto&&)
                {
                    if (!*alive) return;
                    if (m_picture.kind != BackdropKind::Picture || m_picture.fit != PictureFit::Fill)
                    {
                        return;
                    }

                    // The first size makes the picture at once; later ones wait until the resize stops.
                    if (m_pictureTarget.IsEmpty())
                    {
                        Guarded(L"backdrop picture", [this] { RequestPicture(); });
                    }
                    else
                    {
                        m_pictureTimer.Stop();
                        m_pictureTimer.Start();
                    }
                });
        }

        // Until the dock area has a size, the theme color shows; its first size brings the picture.
        auto target = FillTargetFor(m_backdrop.ActualWidth(), m_backdrop.ActualHeight(), m_picture.blur);

        if (target.IsEmpty() || target == m_pictureTarget)
        {
            return;
        }

        m_pictureTarget = target;
        std::wstring token = std::format(L"{}|{}x{}|{}", m_pictureToken, target.width, target.height, target.blurRadius);
        m_backdrop.Tag(winrt::box_value(token));
        LoadPicture(winrt::make_weak(m_backdrop), m_window.DispatcherQueue(), m_picture, target, token);
    }

    namespace
    {
        // How the menu bar sits in the title bar. Its items use the Window title bars font, and
        // their text shares the title's line box and top offset (TitleBarTextLine), so both
        // baselines are on the same row of pixels. Menus that drop down keep the Menus font.
        struct MenuFit
        {
            double itemHeight = 0;
            double itemTop = 0;
            double textPadding = 0;
            Edges padding;
            ResolvedFont font;
            TitleTextLine line;
            double capitals = 0;   // CapitalsShift
        };

        // Every offset is a whole number of device pixels at "scale" (PlaceMenuBar), so the title and
        // the menu text round to the same pixel row even at 125%.
        MenuFit MenuFitFor(_In_ Appearance const& appearance, _In_ DensitySizes const& sizes, _In_ double scale)
        {
            MenuFit fit;
            double inner = sizes.titleBarHeight - 1;   // inside the title bar's bottom border
            fit.font = appearance.Resolve(FontPlace::TitleBars);
            auto place = PlaceMenuBar(inner, fit.font.size, sizes.menuBarItemHeight, scale);
            fit.line = place.line;
            fit.itemHeight = place.itemHeight;
            fit.itemTop = place.itemTop;
            fit.textPadding = place.textPadding;
            fit.padding = sizes.menuBarItemPadding;
            return fit;
        }

        // Centers the letters by their capitals, level with the icons (otherwise the title and menus
        // don't look centered). A Tight line box (top of the capitals to the baseline)
        // centered them but clipped p, q, g, and y. So the text keeps its full line box and is moved,
        // by a render transform, to put the capitals in the middle. The room above the capitals and below the
        // baseline comes from WinUI's own line boxes for the font (Segoe UI Variable Text at 11 epx:
        // 13.6 high, 2.4 above the capitals, 8 for the capitals, 3.2 below the baseline, so the
        // capitals sit 0.4 epx above the middle), so any font picked for title bars works.
        //
        // WinUI measures text only in a live tree (an element by itself measures 0 high), so the
        // measuring text goes into "host" for a moment. Without a host, or before the window is up,
        // only an earlier answer is given; "known" says whether there was one.
        double CapitalsShift(_In_ controls::Panel const& host, _In_ std::wstring const& family, _In_ double fontSize, _In_ double scale, _Out_opt_ bool* known = nullptr)
        {
            static std::map<std::tuple<std::wstring, double, double>, double> cache;
            auto key = std::make_tuple(family, fontSize, scale);

            if (known)
            {
                *known = false;
            }

            if (auto found = cache.find(key); found != cache.end())
            {
                if (known)
                {
                    *known = true;
                }

                return found->second;
            }

            if (!host || !host.XamlRoot())
            {
                return 0;
            }

            auto height = [&](xaml::TextLineBounds bounds)
            {
                controls::TextBlock probe;
                // Capitals only: a Tight box runs from the top of the letters to the bottom of the lowest one.
                probe.Text(L"H");
                probe.FontSize(fontSize);
                if (!family.empty())
                {
                    probe.FontFamily(media::FontFamily(family));
                }

                probe.LineHeight(0);
                probe.LineStackingStrategy(xaml::LineStackingStrategy::MaxHeight);
                probe.TextLineBounds(bounds);
                probe.Opacity(0);
                probe.IsHitTestVisible(false);
                automation::AutomationProperties::SetAccessibilityView(probe, automation::Peers::AccessibilityView::Raw);
                host.Children().Append(probe);
                probe.Measure({ 1000.0f, 1000.0f });
                double measured = probe.DesiredSize().Height;
                uint32_t index = 0;

                if (host.Children().IndexOf(probe, index))
                {
                    host.Children().RemoveAt(index);
                }

                return measured;
            };

            double full = height(xaml::TextLineBounds::Full);
            double above = full - height(xaml::TextLineBounds::TrimToCapHeight);
            double capitals = height(xaml::TextLineBounds::Tight);
            // Positive: the capitals sit below the middle of the box, so the text moves up. The box
            // is centered on a whole device pixel, so the move is whole pixels too (half or more is
            // one), drawn with a render transform: layout would round a smaller move away.
            double low = above + capitals / 2 - full / 2;
            // WinUI's sizes come back a hair under a half pixel (0.49999995), so half counts as one.
            double pixels = std::floor(std::abs(low) * scale + 0.5 + 0.01);
            double margin = (low > 0 ? -pixels : pixels) / scale;

            if (full <= 0 || capitals <= 0)
            {
                return 0;
            }

            cache[key] = margin;

            if (known)
            {
                *known = true;
            }

            return margin;
        }

        void ApplyLine(_In_ controls::ContentPresenter const& presenter, _In_ double capitals)
        {
            presenter.LineHeight(0);
            presenter.LineStackingStrategy(xaml::LineStackingStrategy::MaxHeight);
            presenter.TextLineBounds(xaml::TextLineBounds::Full);
            presenter.VerticalAlignment(xaml::VerticalAlignment::Center);
            presenter.Margin({});
            media::TranslateTransform move;
            move.Y(capitals);
            presenter.RenderTransform(move);
        }
        template <typename T>
        T FindDescendant(_In_ xaml::DependencyObject const& root)
        {
            int32_t count = media::VisualTreeHelper::GetChildrenCount(root);

            for (int32_t i = 0; i < count; i++)
            {
                auto child = media::VisualTreeHelper::GetChild(root, i);

                if (auto found = child.try_as<T>())
                {
                    return found;
                }

                if (auto deeper = FindDescendant<T>(child))
                {
                    return deeper;
                }
            }

            return nullptr;
        }

        // WinUI's menu bar sizes itself for a 40 epx bar with StaticResources (MenuBarHeight, the
        // item button's 10,4 padding) that can't be overridden from outside, so each item is fitted
        // in code: its height and top, no margin, and its button's padding, font, and line box.
        void FitMenuBarItem(_In_ controls::MenuBarItem const& item, _In_ MenuFit const& fit)
        {
            item.Height(fit.itemHeight);
            item.UseLayoutRounding(true);
            item.MinHeight(0);
            item.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 2, 0));
            item.VerticalAlignment(xaml::VerticalAlignment::Center);
            item.FocusVisualMargin(xaml::ThicknessHelper::FromUniformLength(0));
            item.FontSize(fit.font.size);
            item.FontFamily(media::FontFamily(fit.font.family));

            auto fitButton = [](controls::MenuBarItem const& owner, MenuFit const& fit)
            {
                if (auto button = FindDescendant<controls::Button>(owner))
                {
                    // The text's top inside the item is the title's top less the item's own top.
                    button.Padding(xaml::ThicknessHelper::FromLengths(fit.padding.left, 0, fit.padding.right, 0));
                    button.MinHeight(0);
                    button.FontSize(fit.font.size);
                    button.FontFamily(media::FontFamily(fit.font.family));
                    button.VerticalContentAlignment(xaml::VerticalAlignment::Center);

                    if (auto presenter = FindDescendant<controls::ContentPresenter>(button))
                    {
                        ApplyLine(presenter, fit.capitals);
                    }
                    else if (auto own = button.try_as<controls::ContentPresenter>())
                    {
                        ApplyLine(own, fit.capitals);
                    }
                }
            };

            if (media::VisualTreeHelper::GetChildrenCount(item) > 0)
            {
                fitButton(item, fit);
            }
            else
            {
                // Its template isn't applied yet; fit the button when it is.
                auto token = std::make_shared<winrt::event_token>();
                *token = item.Loaded([fitButton, fit, token](foundation::IInspectable const& sender, auto&&)
                    {
                        auto owner = sender.as<controls::MenuBarItem>();
                        owner.Loaded(*token);

                        // The capitals may have been measured since this was queued (the title bar
                        // loads first): use what's known now, not the 0 from before.
                        auto now = fit;
                        auto root = owner.XamlRoot();
                        now.capitals = CapitalsShift(nullptr, fit.font.family, fit.font.size, root ? root.RasterizationScale() : 1.0);
                        fitButton(owner, now);
                    });
            }
        }
    }

    _Use_decl_annotations_
    void HostWindow::FitTitleContent(Appearance const& appearance, DensitySizes const& sizes)
    {
        auto fit = MenuFitFor(appearance, sizes, Scale());
        m_title.UseLayoutRounding(true);

        // The window's title, centered by its capitals like the menu items' text (ApplyLine), in the
        // bar above its 1 epx bottom border.
        bool known = false;
        fit.capitals = CapitalsShift(m_titleBar, fit.font.family, fit.font.size, Scale(), &known);

        // Before the window is up the text can't be measured: fit again once it is.
        if (!known && m_titleBar)
        {
            auto token = std::make_shared<winrt::event_token>();
            *token = m_titleBar.Loaded([this, token, alive = m_alive](foundation::IInspectable const& sender, auto&&)
                {
                    sender.as<controls::Grid>().Loaded(*token);
                    if (!*alive) return;
                    FitTitleContent(m_manager->ShownAppearance(), m_manager->Sizes());
                });
        }
        m_title.VerticalAlignment(xaml::VerticalAlignment::Center);
        // With a name plate, room between the name and the plate's curved edge.
        m_title.Margin(xaml::ThicknessHelper::FromLengths(0, 0, m_namePlate ? 12 + NamePlateCurve : 0, 1));
        media::TranslateTransform move;
        move.Y(fit.capitals);
        m_title.RenderTransform(move);
        m_title.LineHeight(0);
        m_title.LineStackingStrategy(xaml::LineStackingStrategy::MaxHeight);
        m_title.TextLineBounds(xaml::TextLineBounds::Full);

        // The title content is the menu bar, or a panel with the menu bar in it (an app can put a switch or
        // other controls beside the menus).
        auto bar = m_titleContent ? m_titleContent.try_as<controls::MenuBar>() : nullptr;
        bool const direct = bar != nullptr;

        if (auto panel = !bar && m_titleContent ? m_titleContent.try_as<controls::Panel>() : nullptr)
        {
            for (auto const& child : panel.Children())
            {
                if ((bar = child.try_as<controls::MenuBar>()))
                {
                    break;
                }
            }
        }

        if (!bar)
        {
            return;
        }

        bar.MinHeight(0);
        bar.UseLayoutRounding(true);
        bar.Height(fit.itemHeight);
        bar.VerticalAlignment(xaml::VerticalAlignment::Center);
        bar.Margin(xaml::ThicknessHelper::FromLengths(direct ? (m_namePlate ? 4 : 12) : 0, 0, 0, 1));

        for (auto const& item : bar.Items())
        {
            FitMenuBarItem(item, fit);
        }

        // Items the app adds later (a rebuilt menu) are fitted the same way. One handler per bar.
        if (bar != m_fittedMenu)
        {
            m_menuLayoutEvent.revoke();
            m_fittedMenu = bar;
            // MenuBar.Items isn't observable, so a cheap check after layout finds new ones.
            winrt::weak_ref<controls::MenuBar> weak = bar;
            m_menuLayoutEvent = bar.LayoutUpdated(winrt::auto_revoke, [weak, manager = m_manager, alive = m_alive](auto&&, auto&&)
                {
                    if (!*alive) return;
                    auto owner = weak.get();

                    if (!owner)
                    {
                        return;
                    }

                    auto root = owner.XamlRoot();
                    auto now = MenuFitFor(manager->ShownAppearance(), manager->Sizes(), root ? root.RasterizationScale() : 1.0);
                    now.capitals = CapitalsShift(nullptr, now.font.family, now.font.size, root ? root.RasterizationScale() : 1.0);

                    for (auto const& item : owner.Items())
                    {
                        if (item.Height() != now.itemHeight)
                        {
                            FitMenuBarItem(item, now);
                        }
                    }
                });
        }
    }
    void HostWindow::KeepStartFocusOffTheMenus()
    {
        if (!m_isMain)
        {
            return;
        }

        // When the window first activates, WinUI gives the first tab stop the focus, which is the
        // first menu ("File"), and shows its focus box. The panes should have it instead.
        auto done = std::make_shared<bool>(false);
        m_activatedEvent = m_window.Activated(winrt::auto_revoke, [this, done, alive = m_alive](auto&&, xaml::WindowActivatedEventArgs const& args)
            {
                if (!*alive || *done || args.WindowActivationState() == xaml::WindowActivationState::Deactivated)
                {
                    return;
                }

                *done = true;
                m_window.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [this, alive = m_alive]
                    {
                        if (!*alive) return;
                        Guarded(L"start focus", [&]
                            {
                                // Whatever WinUI focused on activation (the first tab stop, which was the
                                // first menu), focus goes to the pane in pointer state, which draws no
                                // focus rectangle until the keyboard is used.
                                m_manager->FocusPane(m_manager->FocusedPane(), false);
                            });
                    });
            });
    }
}