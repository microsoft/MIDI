// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layouts as JSON. One file holds every window, its dock tree, the showing tab in each group,
// splitter proportions, pins, each window's monitor and place, and the outside windows.
// Optional "closed" entries retain a closed pane's neighbor, side, and former floating host.
// Optional "showSingleTab" lists panes that keep their tab when alone in a floating window.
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
// "closed": [{"pane":"meter","window":2,"nextTo":"","side":"center",
//             "floating":{"name":"Meters","pinned":true,"placement":{ ... }}}]
// A closed pane's "window" is a one-based index in "windows", or a shared reference greater than
// that array's size when the host was removed. Zero means no host. "floating" is optional.
// "lastFloating": [{"pane":"meter","placement":{ ... }}] is optional too: where each pane's
// floating window was when the pane last left one, so floating the pane again puts it back.
// Old readers ignore these entries; files without them keep the usual Open fallback.

#pragma once

#include "DockLayout.h"

#include <optional>
#include <string>
#include <string_view>

namespace docking
{
    constexpr int LayoutFormat = 1;

    std::wstring ToJson(_In_ Layout const& layout, _In_ int order = 0);

    // Nothing, with the reason in error, for text that isn't a layout this version reads,
    // including one with a value of the wrong JSON type. Numbers too large or small for the
    // whole number they're read as take that type's nearest limit. Other failures, such as
    // running out of memory, still throw.
    std::optional<Layout> FromJson(_In_ std::wstring_view json, _Out_opt_ std::wstring* error = nullptr, _Out_opt_ int* order = nullptr);
}
