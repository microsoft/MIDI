// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The dock guides and drop preview window. See GuideOverlay.h.

#include "pch.h"
#include "GuideOverlay.h"

namespace docking::ui
{
    namespace
    {
        constexpr wchar_t ClassName[] = L"DockingGuideOverlay";

        D2D1_COLOR_F FromColorRef(_In_ COLORREF c, _In_ float alpha = 1.0f)
        {
            return D2D1_COLOR_F{ GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha };
        }

        D2D1_COLOR_F FromColor(_In_ winrt::Windows::UI::Color c)
        {
            return D2D1_COLOR_F{ c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, 1.0f };
        }

        D2D1_COLOR_F WithAlpha(_In_ D2D1_COLOR_F c, _In_ float alpha)
        {
            c.a = alpha;
            return c;
        }

        D2D1_RECT_F ToLocal(_In_ Rect r, _In_ Rect area)
        {
            return D2D1::RectF(float(r.x - area.x), float(r.y - area.y), float(r.Right() - area.x), float(r.Bottom() - area.y));
        }

        void RegisterOverlayClass()
        {
            static bool registered = false;

            if (registered)
            {
                return;
            }

            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = ClassName;
            RegisterClassExW(&wc);
            registered = true;
        }
    }

    _Use_decl_annotations_
    GuideColors CurrentGuideColors(bool dark)
    {
        GuideColors colors;
        HIGHCONTRASTW hc{};
        hc.cbSize = sizeof(hc);

        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON))
        {
            colors.accent = FromColorRef(GetSysColor(COLOR_HIGHLIGHT));
            colors.onAccent = FromColorRef(GetSysColor(COLOR_HIGHLIGHTTEXT));
            colors.plate = FromColorRef(GetSysColor(COLOR_WINDOW));
            colors.button = FromColorRef(GetSysColor(COLOR_WINDOW));
            colors.edge = FromColorRef(GetSysColor(COLOR_WINDOWTEXT));
            colors.part = FromColorRef(GetSysColor(COLOR_WINDOWTEXT));
            colors.focus = FromColorRef(GetSysColor(COLOR_HOTLIGHT));
            return colors;
        }

        try
        {
            winrt::Windows::UI::ViewManagement::UISettings settings;
            using winrt::Windows::UI::ViewManagement::UIColorType;
            colors.accent = FromColor(settings.GetColorValue(dark ? UIColorType::AccentLight2 : UIColorType::AccentDark1));
        }
        catch (...)
        {
            // The defaults below stand in for the accent color.
            LOG_CAUGHT_EXCEPTION();
        }

        if (dark)
        {
            colors.onAccent = D2D1_COLOR_F{ 0.0f, 0.0f, 0.0f, 1.0f };
            colors.plate = D2D1_COLOR_F{ 0.17f, 0.17f, 0.18f, 0.96f };
            colors.button = D2D1_COLOR_F{ 0.25f, 0.25f, 0.27f, 1.0f };
            colors.edge = D2D1_COLOR_F{ 0.42f, 0.42f, 0.45f, 1.0f };
            colors.part = D2D1_COLOR_F{ 0.50f, 0.50f, 0.54f, 1.0f };
            colors.focus = D2D1_COLOR_F{ 1.0f, 1.0f, 1.0f, 1.0f };
        }
        else
        {
            colors.onAccent = D2D1_COLOR_F{ 1.0f, 1.0f, 1.0f, 1.0f };
            colors.plate = D2D1_COLOR_F{ 1.0f, 1.0f, 1.0f, 0.97f };
            colors.button = D2D1_COLOR_F{ 0.93f, 0.93f, 0.94f, 1.0f };
            colors.edge = D2D1_COLOR_F{ 0.60f, 0.60f, 0.64f, 1.0f };
            colors.part = D2D1_COLOR_F{ 0.62f, 0.62f, 0.66f, 1.0f };
            colors.focus = D2D1_COLOR_F{ 0.0f, 0.0f, 0.0f, 1.0f };
        }

        return colors;
    }

    GuideOverlay::GuideOverlay()
    {
        RegisterOverlayClass();
        m_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            ClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_factory.put());

        if (m_factory)
        {
            auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            m_factory->CreateDCRenderTarget(&props, m_target.put());
        }
    }

    GuideOverlay::~GuideOverlay()
    {
        if (m_hwnd)
        {
            DestroyWindow(m_hwnd);
        }
    }

    void GuideOverlay::Hide()
    {
        if (m_visible)
        {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
    }

    _Use_decl_annotations_
    void GuideOverlay::Show(OverlayScene const& scene, GuideColors const& colors)
    {
        if (!m_hwnd || !m_target || scene.area.Empty())
        {
            Hide();
            return;
        }

        Rect area = scene.area;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = area.width;
        bmi.bmiHeader.biHeight = -area.height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        wil::unique_hdc screen(GetDC(nullptr));
        wil::unique_hdc memory(CreateCompatibleDC(screen.get()));
        wil::unique_hbitmap bitmap(CreateDIBSection(screen.get(), &bmi, DIB_RGB_COLORS, &bits, nullptr, 0));

        if (!bitmap)
        {
            return;
        }

        auto old = SelectObject(memory.get(), bitmap.get());
        RECT bindRect{ 0, 0, area.width, area.height };
        m_target->BindDC(memory.get(), &bindRect);
        m_target->BeginDraw();
        m_target->Clear(D2D1_COLOR_F{ 0, 0, 0, 0 });

        float s = static_cast<float>(scene.scale);
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        m_target->CreateSolidColorBrush(colors.accent, brush.put());

        auto fillRound = [&](D2D1_RECT_F r, float radius, D2D1_COLOR_F c)
        {
            brush->SetColor(c);
            m_target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush.get());
        };

        auto strokeRound = [&](D2D1_RECT_F r, float radius, D2D1_COLOR_F c, float width)
        {
            brush->SetColor(c);
            m_target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush.get(), width);
        };

        if (scene.preview)
        {
            auto r = ToLocal(*scene.preview, area);
            r.left += 2 * s;
            r.top += 2 * s;
            r.right -= 2 * s;
            r.bottom -= 2 * s;
            fillRound(r, 4 * s, WithAlpha(colors.accent, 0.30f));
            strokeRound(r, 4 * s, colors.accent, 2 * s);
        }

        if (scene.diamond)
        {
            auto d = ToLocal(*scene.diamond, area);
            float cx = (d.left + d.right) / 2;
            float cy = (d.top + d.bottom) / 2;
            float half = 48 * s;
            m_target->SetTransform(D2D1::Matrix3x2F::Rotation(45.0f, D2D1::Point2F(cx, cy)));
            auto plate = D2D1::RectF(cx - half, cy - half, cx + half, cy + half);
            fillRound(plate, 10 * s, colors.plate);
            strokeRound(plate, 10 * s, colors.edge, 1 * s);
            m_target->SetTransform(D2D1::Matrix3x2F::Identity());
        }

        auto drawGuide = [&](Guide const& g)
        {
            bool hot = scene.hot && scene.hot->kind == g.kind && scene.hot->side == g.side && scene.hot->rect == g.rect;
            bool focus = scene.keyboardFocus && scene.keyboardFocus->kind == g.kind && scene.keyboardFocus->side == g.side && scene.keyboardFocus->rect == g.rect;
            auto r = ToLocal(g.rect, area);

            if (g.kind == GuideKind::Edge)
            {
                auto shadow = r;
                shadow.left -= 3 * s;
                shadow.top -= 3 * s;
                shadow.right += 3 * s;
                shadow.bottom += 3 * s;
                fillRound(shadow, 8 * s, colors.plate);
            }

            fillRound(r, 6 * s, hot ? colors.accent : colors.button);
            strokeRound(r, 6 * s, hot ? colors.focus : colors.edge, 1 * s);

            float pad = 5 * s;
            float bar = 9 * s;
            auto inner = D2D1::RectF(r.left + pad, r.top + pad, r.right - pad, r.bottom - pad);
            D2D1_RECT_F target = inner;
            D2D1_RECT_F rest = inner;
            bool hasRest = true;

            switch (g.side)
            {
            case Side::Left:
                target.right = inner.left + bar;
                rest.left = target.right + 2 * s;
                break;
            case Side::Right:
                target.left = inner.right - bar;
                rest.right = target.left - 2 * s;
                break;
            case Side::Top:
                target.bottom = inner.top + bar;
                rest.top = target.bottom + 2 * s;
                break;
            case Side::Bottom:
                target.top = inner.bottom - bar;
                rest.bottom = target.top - 2 * s;
                break;
            case Side::Center:
                // A tab on top of a page.
                target.bottom = inner.top + 7 * s;
                target.right = inner.left + 12 * s;
                rest.top = target.bottom;
                break;
            }

            D2D1_COLOR_F targetColor = hot ? colors.onAccent : colors.accent;
            D2D1_COLOR_F restColor = hot ? WithAlpha(colors.onAccent, 0.45f) : colors.part;

            if (g.side == Side::Center)
            {
                restColor = targetColor;
            }

            fillRound(target, 2 * s, targetColor);

            if (hasRest)
            {
                fillRound(rest, 2 * s, restColor);
            }

            if (focus)
            {
                auto ring = r;
                ring.left -= 4 * s;
                ring.top -= 4 * s;
                ring.right += 4 * s;
                ring.bottom += 4 * s;
                strokeRound(ring, 8 * s, colors.focus, 3 * s);
            }
        };

        for (auto const& g : scene.groupGuides)
        {
            drawGuide(g);
        }

        for (auto const& g : scene.edgeGuides)
        {
            drawGuide(g);
        }

        m_target->EndDraw();

        POINT position{ area.x, area.y };
        SIZE size{ area.width, area.height };
        POINT source{ 0, 0 };
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(m_hwnd, screen.get(), &position, &size, memory.get(), &source, 0, &blend, ULW_ALPHA);
        SelectObject(memory.get(), old);
        SetWindowPos(m_hwnd, HWND_TOPMOST, area.x, area.y, area.width, area.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        m_visible = true;
    }
}
