// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <windows.h>
#include <unknwn.h>
#include <restrictederrorinfo.h>
#include <hstring.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <shobjidl_core.h>
#include <shlobj_core.h>
#include <knownfolders.h>
#include <pathcch.h>
#include <commctrl.h>

#include <winmeta.h>
#include <TraceLoggingProvider.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

// Must come before the other WIL headers: it teaches WIL about cppwinrt exceptions. Without it,
// LOG_CAUGHT_EXCEPTION on a winrt::hresult_error is treated as an unknown exception and fail-fasts
// the process (0x8007023E) instead of logging.
#include <wil/cppwinrt.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wil/result_macros.h>
#include <wil/tracelogging.h>
#include <wil/registry.h>
#include <wil/registry_helpers.h>

#undef GetCurrentTime
#undef small

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>

#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Composition.SystemBackdrops.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>

#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.Legacy.h>
#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>
#include <winrt/Windows.Devices.Midi2.Reporting.h>
#include <winrt/Windows.Devices.Midi2.ServiceConfig.h>
#include <winrt/Windows.Devices.Midi2.Transports.Synth.h>

#include <microsoft.ui.xaml.window.h>
#include <shobjidl.h>

// projection for the shared user tool types, generated from midi-app-shared\MidiAppShared.idl
#include <winrt/MidiAppShared.h>

namespace foundation = ::winrt::Windows::Foundation;
namespace collections = ::winrt::Windows::Foundation::Collections;
namespace json = ::winrt::Windows::Data::Json;
namespace xaml = ::winrt::Microsoft::UI::Xaml;
namespace controls = ::winrt::Microsoft::UI::Xaml::Controls;
namespace media = ::winrt::Microsoft::UI::Xaml::Media;
namespace midi2 = ::winrt::Windows::Devices::Midi2;
namespace midi2enum = ::winrt::Windows::Devices::Midi2::Enumeration;
namespace midi2legacy = ::winrt::Windows::Devices::Midi2::Enumeration::Legacy;
namespace midi2msg = ::winrt::Windows::Devices::Midi2::Utilities::Messages;
namespace midi2rept = ::winrt::Windows::Devices::Midi2::Reporting;
namespace midi2config = ::winrt::Windows::Devices::Midi2::ServiceConfig;
namespace midi2synth = ::winrt::Windows::Devices::Midi2::Transports::Synth;
namespace appshared = ::winrt::MidiAppShared;

#include "Telemetry.h"

#include "SingleInstance.h"
#include "PreviewBuild.h"
#include "LiveRegion.h"
#include "WindowChrome.h"
#include "AppearanceFlyout.h"
#include "EndpointImageAssets.h"
#include "MidiEndpointHelpers.h"

// XAML generated type info activates these shared types by name, so their declarations have to
// be reachable from every translation unit.
#include "EndpointChoice.h"
#include "NamedChoice.h"
#include "ChoiceList.h"

// same reason: the row types are used from data templates but have no .xaml file of their own
#include "SettingsItems.h"

// Settings for the notifications app, which is a separate process. The defs header is the
// contract shared with it.
#include "..\midi-notifications\notification_settings_defs.h"
#include "NotificationSettings.h"

// How the other MIDI tools ask this app to open one of its dialogs.
#include "settings_app_launch_defs.h"
