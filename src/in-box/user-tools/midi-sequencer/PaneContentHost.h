// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midisequencer
{
    // The docking library takes a pane's content out of its window and puts it back whenever tabs
    // change, panes float or dock, and windows are rebuilt, sometimes more than once in one pass.
    // A Win2D CanvasControl counts its Loaded and Unloaded events. When an element joins a window
    // and leaves it again before its Loaded is raised, WinUI still raises its Unloaded, so the
    // count drops below zero and that canvas never draws again.
    //
    // This returns a host for the library to show in place of the content. When the host really
    // leaves its window, the content is taken out of it, so the library's later passes over a
    // hidden pane never reach its canvases. When the host is loaded in a window again, the content
    // goes back in, and every Win2D canvas in it is asked to draw, as it is when the window is shown.
    //
    // Call it once in each pane's create callback, and return the host to the library.
    xaml::UIElement HostPaneContent(_In_ xaml::UIElement const& paneContent, _In_ winrt::hstring const& paneId);
}
