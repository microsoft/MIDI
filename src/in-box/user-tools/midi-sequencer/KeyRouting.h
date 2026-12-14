// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Which keys the window's own shortcuts leave to the part of the window that has the focus
// (design section 64). The window's shortcuts run before the focused part sees a key, so each
// shortcut first asks this. Free of pch.h and XAML like the rest of the model, so the unit tests
// use the same code.

#include <sal.h>

#include <cstdint>

namespace midisequencer
{
    // The part of the window that has the focus.
    enum class FocusedPart : uint8_t
    {
        Other,

        // A text box, a number box or a combo box: every key is typing.
        Text,

        // A drawing that takes letters, arrows and Page keys of its own, such as the Strum's lane
        // of strokes or the guitar neck.
        OwnKeys,

        // The bar under the timeline, a list or a slider: they keep their own Home, End and Page
        // keys.
        PageKeys,

        Timeline,
        Launcher,

        // The clip editor showing notes, with the clip's lanes under them.
        ClipEditor,

        PatternEditor,

        // A scene pad in the stage view (design section 73): Space launches it, as Enter does.
        StagePad,

        // A track's M or S on its header or mixer strip (design section 76). It takes none of the
        // window's keys, so Space plays and stops there, as on R, T, I and E (which are Other).
        // Enter, which isn't one of them, clicks it, and held down holds it.
        TrackFlag,
    };

    // The window's shortcuts that a focused part might want for itself.
    enum class WindowKey : uint8_t
    {
        Other,
        Space,
        Delete,
        Home,
        End,
        PageUp,
        PageDown,
    };

    // True when the key belongs to the focused part, not to the window's shortcut. A step in the
    // pattern editor takes Space only once the arrow keys picked it, so after a click Space still
    // plays and stops.
    constexpr bool FocusedPartTakesKey(
        _In_ FocusedPart part,
        _In_ WindowKey key,
        _In_ bool control,
        _In_ bool patternStepPickedByKeys) noexcept
    {
        if (part == FocusedPart::Text)
        {
            return true;
        }

        // Ctrl shortcuts such as Undo work everywhere else. A list, a slider and the bar under the
        // timeline keep Ctrl+Home and Ctrl+End too, which go to the start and end of the song
        // anywhere else.
        if (control)
        {
            return part == FocusedPart::PageKeys && (key == WindowKey::Home || key == WindowKey::End);
        }

        switch (part)
        {
        case FocusedPart::OwnKeys:
            return true;

        case FocusedPart::PageKeys:
            return key == WindowKey::Home || key == WindowKey::End || key == WindowKey::PageUp || key == WindowKey::PageDown;

        case FocusedPart::PatternEditor:
            return key == WindowKey::Delete || (key == WindowKey::Space && patternStepPickedByKeys);

        case FocusedPart::ClipEditor:
        case FocusedPart::Launcher:
            return key == WindowKey::Delete;

        case FocusedPart::StagePad:
            return key == WindowKey::Space;

        default:
            return false;
        }
    }
}
