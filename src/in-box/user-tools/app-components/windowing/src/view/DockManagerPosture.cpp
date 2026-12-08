// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tablet posture: Touch density while a convertible is folded or a slate has no keyboard, when
// Appearance::touchInTabletPosture is on.
// The user's own density is never changed; the shown appearance is computed from it.
//
// Why these signals (all supported for an unpackaged desktop window): SM_CONVERTIBLESLATEMODE is
// how Windows 11 reports a 2-in-1's posture to desktop apps, with WM_SETTINGCHANGE
// "ConvertibleSlateMode" when it changes; it's only meaningful on a portable PC with a touch screen,
// so the platform role and SM_MAXIMUMTOUCHES gate it. UIViewSettings::UserInteractionMode, read
// through IUIViewSettingsInterop::GetForWindow (UIViewSettings::GetForCurrentView needs a
// CoreWindow, which a WinUI 3 desktop window doesn't have), covers Windows 10's tablet mode and
// is announced with WM_SETTINGCHANGE "UserInteractionMode".

#include "pch.h"
#include "DockManager.h"
#include "HostWindow.h"
#include "DockTrace.h"
#include "TabletPosture.h"

#include <powerbase.h>
#include <UIViewSettingsInterop.h>

#pragma comment(lib, "powrprof.lib")

namespace docking::ui
{
    namespace
    {
        bool TouchInteraction(_In_opt_ HWND hwnd)
        {
            if (!hwnd)
            {
                return false;
            }

            try
            {
                namespace vm = winrt::Windows::UI::ViewManagement;
                auto interop = winrt::get_activation_factory<vm::UIViewSettings, IUIViewSettingsInterop>();
                vm::UIViewSettings settings{ nullptr };
                winrt::check_hresult(interop->GetForWindow(hwnd, winrt::guid_of<vm::UIViewSettings>(), winrt::put_abi(settings)));
                return settings.UserInteractionMode() == vm::UserInteractionMode::Touch;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }
    }

    bool DockManager::DetectTabletPosture() const
    {
        wchar_t forced[16]{};
        DWORD length = GetEnvironmentVariableW(L"DOCKING_FORCE_TABLET", forced, ARRAYSIZE(forced));

        if (length > 0 && length < ARRAYSIZE(forced))
        {
            if (auto value = ForcedTabletPosture(forced))
            {
                return *value;
            }
        }

        HWND main = nullptr;

        for (auto const& [id, host] : m_hosts)
        {
            if (host->IsMain())
            {
                main = host->Hwnd();
            }
        }

        auto role = PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V2);
        PostureSignals signals;
        signals.touchScreen = GetSystemMetrics(SM_MAXIMUMTOUCHES) > 0;
        signals.docked = GetSystemMetrics(SM_SYSTEMDOCKED) != 0;
        signals.portable = role == PlatformRoleMobile || role == PlatformRoleSlate;
        signals.slateMode = GetSystemMetrics(SM_CONVERTIBLESLATEMODE) == 0;
        signals.touchInteraction = TouchInteraction(main);
        return docking::InTabletPosture(signals);
    }

    void DockManager::UpdateShownAppearance()
    {
        if (!m_postureChecked)
        {
            m_postureChecked = true;
            m_tabletPosture = DetectTabletPosture();
        }

        m_shown = m_appearance.ForPosture(m_tabletPosture);
        m_sizes = SizesFor(m_shown.density);
    }

    void DockManager::RecheckPosture()
    {
        bool now = DetectTabletPosture();
        m_postureChecked = true;

        if (now == m_tabletPosture)
        {
            return;
        }

        m_tabletPosture = now;
        Trace(now ? L"tablet posture: on" : L"tablet posture: off");
        Density before = m_shown.density;
        UpdateShownAppearance();

        if (m_appearance.touchInTabletPosture || m_shown.density != before)
        {
            ApplyAppearanceToWindows();
        }
    }

    _Use_decl_annotations_
    void DockManager::OnSettingChange(std::wstring_view area)
    {
        if (IsPostureSetting(area))
        {
            RecheckPosture();
        }
    }
}
