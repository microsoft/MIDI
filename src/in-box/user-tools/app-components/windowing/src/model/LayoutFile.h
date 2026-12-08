// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layouts as JSON. One file holds every window, its dock tree, the showing tab in each group,
// splitter proportions, pins, each window's monitor and place, and the outside windows.
//
// {
//   "format": 1, "name": "Editing", "order": 3,
//   "windows": [
//     { "main": true, "name": "", "pinned": false, "filled": "",
//       "placement": { "x": 0, "y": 0, "width": 1600, "height": 1000, "monitor": "\\\\.\\DISPLAY1",
//                      "monitorX": 0, "monitorY": 0, "monitorWidth": 2560, "monitorHeight": 1440,
//                      "dpi": 96, "maximized": true },
//       "root": { "split": "horizontal", "weights": [1, 3], "children": [
//                   { "tabs": ["browser", "outline"], "active": 0 },
//                   { "tabs": ["tracks"] } ] },
//       "collapsed": [ { "tabs": ["explorer"], "active": 0, "edge": "bottom", "size": 320,
//                        "beside": ["tracks"], "side": "bottom", "share": 0.35 } ] } ],
//   "outside": [ { "id": "tool:fabrikam-viewer", "pinned": true, "open": true, "placement": { ... } } ]
// }
//
// "collapsed" is optional: groups collapsed to the window's edges. "beside" and "side" say where
// each docks back, "share" how much of that split it takes, and "size" how far it slides out.

#pragma once

#include "DockLayout.h"

#include <optional>
#include <string>
#include <string_view>

namespace docking
{
    constexpr int LayoutFormat = 1;

    std::wstring ToJson(_In_ Layout const& layout, _In_ int order = 0);
    std::optional<Layout> FromJson(_In_ std::wstring_view json, _Out_opt_ std::wstring* error = nullptr, _Out_opt_ int* order = nullptr);
}
