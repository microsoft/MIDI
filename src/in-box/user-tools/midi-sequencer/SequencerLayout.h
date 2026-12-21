// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>
#include "..\app-components\windowing\src\model\DockLayout.h"

#include <string_view>
#include <vector>

namespace midisequencer
{
    bool IsClipEditorLayoutSlot(_In_ std::wstring_view pane) noexcept;

    docking::Layout MakeDefaultSequencerLayout(_In_ bool showMixer);
    bool PlaceFixedSequencerPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    inline constexpr int ChordsWindowWidth = 830;
    inline constexpr int ChordsWindowHeight = 850;
    docking::Rect FirstChordsBounds(_In_ docking::Rect anchor, _In_ docking::Rect work, _In_ uint32_t dpi) noexcept;

    // The toolbar and the arrangement can't be closed, but closing a floating window takes every
    // pane in it, and a layout saved after that doesn't have them. This puts each one that's
    // missing back where it starts, in the main window. Their closed hints go first, so a closed
    // floating window doesn't come back just to hold one. Returns the panes it put back, in order.
    std::vector<docking::PaneId> RestoreRequiredSequencerPanes(_Inout_ docking::Layout& layout);

    // Named and last-used layouts keep one empty editor slot per group, not song-specific tabs.
    // Use this before saving and before registering panes from a loaded layout.
    docking::Layout MakeStoredSequencerLayout(_In_ docking::Layout const& layout);

    // Real editors consume saved slots. Reopened slots join an editor group or open at the bottom.
    bool PlaceNewClipEditor(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Applied to ChangeLayout's candidate. Full screen must not take collapsed peers with it.
    docking::WindowId FloatPaneSeparately(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);
}
