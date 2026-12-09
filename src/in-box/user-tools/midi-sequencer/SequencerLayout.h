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

namespace midisequencer
{
    bool IsClipEditorLayoutSlot(_In_ std::wstring_view pane) noexcept;

    docking::Layout MakeDefaultSequencerLayout(_In_ bool showMixer);
    bool PlaceFixedSequencerPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Named and last-used layouts keep one empty editor slot per group, not song-specific tabs.
    // Use this before saving and before registering panes from a loaded layout.
    docking::Layout MakeStoredSequencerLayout(_In_ docking::Layout const& layout);

    // Real editors consume saved slots. Reopened slots join an editor group or open at the bottom.
    bool PlaceNewClipEditor(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Applied to ChangeLayout's candidate. Full screen must not take collapsed peers with it.
    docking::WindowId FloatPaneSeparately(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);
}
