// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "DockLayout.h"

#include <functional>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace docking::ui
{
    struct HostAppearanceTarget
    {
        WindowId id = NoWindow;
        bool isMain = false;
        winrt::Microsoft::UI::Xaml::Window window{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid root{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid titleBar{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid backdropLayer{ nullptr };
    };

    using HostAppearanceCleanup = std::function<void()>;
    using HostAppearanceAttacher = std::function<HostAppearanceCleanup(HostAppearanceTarget const&)>;
}
