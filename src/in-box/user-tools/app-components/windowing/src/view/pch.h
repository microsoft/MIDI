// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Precompiled header for the docking view (DockingView.lib): WinUI 3 controls built in code.
//
// The namespace aliases below are for this library's .cpp files only. Public headers spell out
// full names, so an app's own aliases (one may call WinUI's windowing namespace `windowing`)
// never collide with ours.

#pragma once

#include <windows.h>
#include <unknwn.h>
#include <restrictederrorinfo.h>
#include <hstring.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <d2d1.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <wil/cppwinrt.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wil/result_macros.h>

#undef GetCurrentTime
#undef small

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include <microsoft.ui.xaml.window.h>

namespace foundation = ::winrt::Windows::Foundation;
namespace xaml = ::winrt::Microsoft::UI::Xaml;
namespace controls = ::winrt::Microsoft::UI::Xaml::Controls;
namespace primitives = ::winrt::Microsoft::UI::Xaml::Controls::Primitives;
namespace media = ::winrt::Microsoft::UI::Xaml::Media;
namespace input = ::winrt::Microsoft::UI::Xaml::Input;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;
namespace peers = ::winrt::Microsoft::UI::Xaml::Automation::Peers;
namespace provider = ::winrt::Microsoft::UI::Xaml::Automation::Provider;
namespace uiwin = ::winrt::Microsoft::UI::Windowing;
namespace xshapes = ::winrt::Microsoft::UI::Xaml::Shapes;
