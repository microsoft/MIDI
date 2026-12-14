// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Is the PC in tablet posture: a convertible folded back or with its keyboard detached, or a
// slate with no keyboard? Plain C++: the view reads the signals from Windows (DockManagerPosture.cpp)
// and this decides, so the rule can be tested without the hardware.
//
// Signals, all from APIs a desktop (unpackaged WinUI 3) window can use:
//   touchScreen     GetSystemMetrics(SM_MAXIMUMTOUCHES) > 0
//   docked          GetSystemMetrics(SM_SYSTEMDOCKED) != 0
//   portable        PowerDeterminePlatformRoleEx says Mobile or Slate (desktops never fold)
//   slateMode       GetSystemMetrics(SM_CONVERTIBLESLATEMODE) == 0, changes announced by
//                   WM_SETTINGCHANGE "ConvertibleSlateMode"
//   touchInteraction UIViewSettings::UserInteractionMode is Touch (Windows 10's tablet mode),
//                   through IUIViewSettingsInterop::GetForWindow, announced by WM_SETTINGCHANGE
//                   "UserInteractionMode"

#pragma once

#include <optional>
#include <string_view>

namespace docking
{
    struct PostureSignals
    {
        bool touchScreen = false;
        bool docked = false;
        bool portable = false;
        bool slateMode = false;
        bool touchInteraction = false;
    };

    // Tablet posture needs a touch screen and no dock; then either Windows' tablet mode is on, or
    // a portable PC reports slate mode. A desktop with a touch monitor never counts.
    bool InTabletPosture(_In_ PostureSignals const& signals);

    // DOCKING_FORCE_TABLET, for trying it on a PC that can't fold: "1" (or yes, on, true) is tablet
    // posture, "0" (or no, off, false) never; anything else (or unset) leaves it to Windows.
    std::optional<bool> ForcedTabletPosture(_In_ std::wstring_view value);

    // Whether WM_SETTINGCHANGE's area names one of the posture signals.
    bool IsPostureSetting(_In_ std::wstring_view area);
}
