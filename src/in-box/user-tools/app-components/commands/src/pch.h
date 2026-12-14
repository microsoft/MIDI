// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Precompiled header for the command library (CommandKit.lib). No WinUI here: only Windows, the
// C++ library, WIL for logging failures, Windows.Data.Json for the overrides file, and
// Windows.Data.Xml.Dom for reading .resw string files.

#pragma once

#include <windows.h>
#include <unknwn.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <coroutine>
#include <cwctype>
#include <variant>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <wil/cppwinrt.h>
#include <wil/result_macros.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Data.Xml.Dom.h>
