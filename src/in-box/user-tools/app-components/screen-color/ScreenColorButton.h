// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "ScreenPickGesture.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <functional>
#include <memory>
#include <utility>
#include <wil/resource.h>
#include <wil/result_macros.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdi32.lib")

namespace screencolor
{
    namespace detail
    {
        class PickSession : public std::enable_shared_from_this<PickSession>
        {
        public:
            PickSession(_In_ winrt::hstring label, _In_ winrt::hstring error, _In_ std::function<void(uint32_t)> picked) :
                m_label(std::move(label)), m_error(std::move(error)), m_picked(std::move(picked)) {}

            ~PickSession() { Cancel(); }

            void Start(_In_ HWND owner)
            {
                if (m_overlay) { return; }
                m_owner = owner;
                THROW_HR_IF(E_HANDLE, !owner || GetWindowThreadProcessId(owner, nullptr) != GetCurrentThreadId());
                auto previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                THROW_LAST_ERROR_IF_NULL(previous);
                auto restore = wil::scope_exit([previous] { SetThreadDpiAwarenessContext(previous); });

                // This window takes the click, not the keyboard focus. A light-dismiss flyout
                // stays open, and the click cannot activate the app underneath the crosshair.
                m_overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                    L"STATIC", nullptr, WS_POPUP | SS_NOTIFY, GetSystemMetrics(SM_XVIRTUALSCREEN),
                    GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN),
                    GetSystemMetrics(SM_CYVIRTUALSCREEN), owner, nullptr, GetModuleHandleW(nullptr), nullptr);
                THROW_LAST_ERROR_IF_NULL(m_overlay);
                auto rollback = wil::scope_exit([this] { Cancel(); });
                THROW_HR_IF(E_FAIL, !SetWindowSubclass(m_overlay, Proc, 1, reinterpret_cast<DWORD_PTR>(this)));
                // Fully transparent layered windows pass clicks through. Alpha 1 keeps hit testing.
                THROW_IF_WIN32_BOOL_FALSE(SetLayeredWindowAttributes(m_overlay, 0, 1, LWA_ALPHA));
                THROW_IF_WIN32_BOOL_FALSE(RegisterHotKey(m_overlay, EscapeId, MOD_NOREPEAT, VK_ESCAPE));
                m_gesture.Start();
                m_cursor = SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                ShowWindow(m_overlay, SW_SHOWNOACTIVATE);
                rollback.release();
            }

            void Cancel() noexcept
            {
                m_gesture.Cancel();
                if (auto window = std::exchange(m_overlay, nullptr)) { LOG_IF_WIN32_BOOL_FALSE(DestroyWindow(window)); }
            }

            void ReportFailure() const noexcept
            {
                MessageBoxW(IsWindow(m_owner) ? m_owner : nullptr, m_error.c_str(), m_label.c_str(), MB_OK | MB_ICONWARNING);
            }

        private:
            static constexpr int EscapeId = 1;
            HWND m_owner{};
            HWND m_overlay{};
            HCURSOR m_cursor{};
            ScreenPickGesture m_gesture;
            winrt::hstring m_label;
            winrt::hstring m_error;
            std::function<void(uint32_t)> m_picked;

            void Select()
            {
                POINT point{};
                THROW_IF_WIN32_BOOL_FALSE(GetPhysicalCursorPos(&point));
                // Remove the input surface before reading. Wait for the desktop compositor so
                // neither its tint nor the crosshair becomes part of the selected color.
                Cancel();
                THROW_IF_FAILED(DwmFlush());
                auto dc = GetDC(nullptr);
                THROW_HR_IF(E_FAIL, !dc);
                auto release = wil::scope_exit([dc] { ReleaseDC(nullptr, dc); });
                auto pixel = GetPixel(dc, point.x, point.y);
                THROW_HR_IF(E_FAIL, pixel == CLR_INVALID);
                m_picked(0xFF000000u | (uint32_t{ GetRValue(pixel) } << 16) |
                    (uint32_t{ GetGValue(pixel) } << 8) | GetBValue(pixel));
            }

            static LRESULT CALLBACK Proc(_In_ HWND window, _In_ UINT msg, _In_ WPARAM wp, _In_ LPARAM lp,
                _In_ UINT_PTR id, _In_ DWORD_PTR data) noexcept
            {
                auto self = reinterpret_cast<PickSession*>(data);
                if (msg == WM_NCDESTROY)
                {
                    if (self->m_overlay == window) { self->m_overlay = nullptr; }
                    self->m_gesture.Cancel();
                    if (self->m_cursor) { SetCursor(std::exchange(self->m_cursor, nullptr)); }
                    UnregisterHotKey(window, EscapeId);
                    RemoveWindowSubclass(window, Proc, id);
                }
                else if (auto hold = self->weak_from_this().lock(); hold && window == self->m_overlay)
                {
                    switch (msg)
                    {
                    case WM_NCHITTEST: return HTCLIENT;
                    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
                    case WM_SETCURSOR:
                        SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                        return TRUE;
                    case WM_LBUTTONDOWN:
                        self->m_gesture.Press();
                        return 0;
                    case WM_LBUTTONUP:
                        if (!self->m_gesture.Release()) { return 0; }
                        try { self->Select(); }
                        catch (...) { LOG_CAUGHT_EXCEPTION(); self->Cancel(); self->ReportFailure(); }
                        return 0;
                    case WM_ACTIVATEAPP:
                        if (wp) { break; }
                        [[fallthrough]];
                    case WM_DISPLAYCHANGE:
                    case WM_CANCELMODE:
                    case WM_CLOSE:
                    case WM_RBUTTONUP:
                    case WM_HOTKEY:
                        self->Cancel();
                        return 0;
                    }
                }
                return DefSubclassProc(window, msg, wp, lp);
            }
        };
    }

    inline winrt::Microsoft::UI::Xaml::Controls::Button MakeButton(_In_ winrt::hstring const& label,
        _In_ winrt::hstring const& hint, _In_ winrt::hstring const& error, _In_ std::function<void(uint32_t)> picked)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        xaml::Controls::Button button;
        xaml::Controls::FontIcon icon;
        icon.Glyph(L"\uEF3C"); // Eyedropper
        icon.FontSize(16);
        button.Content(icon);
        button.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        xaml::Automation::AutomationProperties::SetName(button, label);
        xaml::Automation::AutomationProperties::SetHelpText(button, hint);
        xaml::Controls::ToolTipService::SetToolTip(button, winrt::box_value(hint));
        auto session = std::make_shared<detail::PickSession>(label, error, std::move(picked));
        button.Click([session](auto const& sender, auto&&) noexcept
        {
            try
            {
                auto root = sender.template as<xaml::Controls::Button>().XamlRoot();
                session->Start(winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId()));
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); session->Cancel(); session->ReportFailure(); }
        });
        button.Unloaded([session](auto&&, auto&&) noexcept { session->Cancel(); });
        return button;
    }
}
