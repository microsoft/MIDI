// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Precompiled header for the shortcuts view (ShortcutsView.lib): WinUI 3 controls built in code.
//
// The namespace aliases below are for this library's .cpp files only. Public headers spell out
// full names, so an app's own aliases never collide with ours.

#pragma once

#include <windows.h>
#include <unknwn.h>
#include <restrictederrorinfo.h>
#include <hstring.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// cppwinrt.h first among the WIL headers, so WIL knows winrt::hresult_error when it logs one.
#include <wil/cppwinrt.h>
#include <wil/resource.h>
#include <wil/result_macros.h>

#undef GetCurrentTime
#undef small

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace foundation = ::winrt::Windows::Foundation;
namespace xaml = ::winrt::Microsoft::UI::Xaml;
namespace controls = ::winrt::Microsoft::UI::Xaml::Controls;
namespace primitives = ::winrt::Microsoft::UI::Xaml::Controls::Primitives;
namespace media = ::winrt::Microsoft::UI::Xaml::Media;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;
namespace peers = ::winrt::Microsoft::UI::Xaml::Automation::Peers;
