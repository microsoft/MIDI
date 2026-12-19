// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The order in which a key press is decided, for when the window's panes can float (migration
// contract, section 7). The first rule that takes the key wins:
//
//   1. F7 and F8 step through the setlist, wherever the focus is.
//   2. While the Stage view has the focus, only its keys run as shortcuts.
//   3. The focused part keeps the keys it uses itself (KeyRouting.h, which the window uses today).
//   4. to 6. Shortcuts: one the person assigned, then the Sequencer's own, then the docking
//      defaults.
//
// MainWindowKeyRouting.cpp uses this policy for the window's accelerators. The Stage view's
// existing filter (MainWindowStage.cpp) still applies whenever it is shown, because it covers
// the whole window. Until it becomes a pane, use FocusArea::StagePane whenever it is shown.
//
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include "KeyRouting.h"

#include <sal.h>

#include <cstdint>

namespace midisequencer
{
    // Windows' virtual-key codes, the values of Windows::System::VirtualKey, for the keys the
    // order names.
    namespace RoutedKeys
    {
        inline constexpr uint32_t Enter{ 0x0D };
        inline constexpr uint32_t Space{ 0x20 };
        inline constexpr uint32_t PageUp{ 0x21 };
        inline constexpr uint32_t PageDown{ 0x22 };
        inline constexpr uint32_t End{ 0x23 };
        inline constexpr uint32_t Home{ 0x24 };
        inline constexpr uint32_t Down{ 0x28 };
        inline constexpr uint32_t Delete{ 0x2E };
        inline constexpr uint32_t L{ 0x4C };
        inline constexpr uint32_t R{ 0x52 };
        inline constexpr uint32_t T{ 0x54 };
        inline constexpr uint32_t NumberPad0{ 0x60 };
        inline constexpr uint32_t Multiply{ 0x6A };
        inline constexpr uint32_t Add{ 0x6B };
        inline constexpr uint32_t Subtract{ 0x6D };
        inline constexpr uint32_t Divide{ 0x6F };
        inline constexpr uint32_t F2{ 0x71 };
        inline constexpr uint32_t F7{ 0x76 };
        inline constexpr uint32_t F8{ 0x77 };
        inline constexpr uint32_t F11{ 0x7A };
    }

    // Keep every modifier so a modified function key never acts as a plain footswitch key.
    struct KeyChord
    {
        uint32_t Key{ 0 };
        bool Control{ false };
        bool Shift{ false };
        bool Alt{ false };
        bool Windows{ false };
    };

    // Which window or pane has the focus.
    enum class FocusArea : uint8_t
    {
        // The main window and its docked panes.
        Main,

        // The Stage view.
        StagePane,

        // The Event list keeps its row editing, navigation and Find keys.
        EventList,

        // The Chords window keeps the keys it plays and picks chords with.
        ChordsPane,

        // The Key window keeps the keys it moves around the wheel and the pads with.
        KeyPane,
    };

    // Everything the order needs to know about the focus, read when the key is pressed.
    struct FocusState
    {
        FocusArea Area{ FocusArea::Main };
        FocusedPart Part{ FocusedPart::Other };

        // A step in the pattern editor was picked with the arrow keys since the last click.
        bool PatternStepPickedByKeys{ false };
    };

    // Who gets the key.
    enum class KeyRoute : uint8_t
    {
        // Rule 1: the setlist steps to the previous or next song.
        SetlistStep,

        // Rule 2: the Stage view has the focus and this isn't one of its keys. No shortcut runs.
        // The focused control still gets the key, as it does today, so a box in the Stage view
        // still types.
        StageLeavesOut,

        // Rule 3: the focused part keeps the key. No shortcut runs.
        FocusedPart,

        // Rules 4 to 6: a shortcut runs if one is bound to the key (PickShortcutLayer).
        Shortcut,
    };

    // True when the window handles the key itself. Otherwise it goes on to the focused control.
    constexpr bool WindowHandlesKey(_In_ KeyRoute route) noexcept
    {
        return route == KeyRoute::SetlistStep || route == KeyRoute::Shortcut;
    }

    // The window keys that KeyRouting.h knows about.
    constexpr WindowKey ToWindowKey(_In_ uint32_t key) noexcept
    {
        switch (key)
        {
        case RoutedKeys::Space: return WindowKey::Space;
        case RoutedKeys::Delete: return WindowKey::Delete;
        case RoutedKeys::Home: return WindowKey::Home;
        case RoutedKeys::End: return WindowKey::End;
        case RoutedKeys::PageUp: return WindowKey::PageUp;
        case RoutedKeys::PageDown: return WindowKey::PageDown;
        default: return WindowKey::Other;
        }
    }

    // The keys the Stage view keeps: the transport's, and F11. The same list as
    // MainWindow::StageKeepsShortcut (MainWindowStage.cpp), which the window uses until the Stage
    // view moves into a pane. Former transport keys remain allowed for saved overrides; this
    // list does not assign them. Nothing with Ctrl, because those keys can edit the song.
    constexpr bool StageKeepsKey(_In_ KeyChord chord) noexcept
    {
        if (chord.Control)
        {
            return false;
        }

        switch (chord.Key)
        {
        case RoutedKeys::Space:
        case RoutedKeys::Home:
        case RoutedKeys::End:
        case RoutedKeys::PageUp:
        case RoutedKeys::PageDown:
        case RoutedKeys::L:
        case RoutedKeys::R:
        case RoutedKeys::T:
        case RoutedKeys::F11:
        case RoutedKeys::NumberPad0:
        case RoutedKeys::Multiply:
        case RoutedKeys::Add:
        case RoutedKeys::Subtract:
        case RoutedKeys::Divide:
            return true;

        default:
            return false;
        }
    }

    // A part that holds while a key is down keeps that key, so its key-up reaches it and ends the
    // hold. A track's M or S holds on Enter, and a Stage view pad or effect button on Space. No
    // shortcut may take these from them, even one bound later.
    constexpr bool PartHoldsKey(_In_ FocusedPart part, _In_ KeyChord chord) noexcept
    {
        if (chord.Control)
        {
            return false;
        }

        switch (part)
        {
        case FocusedPart::TrackFlag:
            return chord.Key == RoutedKeys::Enter;

        case FocusedPart::StagePad:
            return chord.Key == RoutedKeys::Space;

        default:
            return false;
        }
    }

    // The keys the Chords window keeps (MainWindowChords.cpp): Space holds a chord, Enter uses it,
    // Esc closes the window, 1 to 7 use the key's chords, A to G start typing a chord, and the
    // arrow keys, with or without Alt, move between chords. Nothing with Ctrl or the Windows key.
    constexpr bool ChordsPaneKeepsKey(_In_ KeyChord chord) noexcept
    {
        if (chord.Control || chord.Windows)
        {
            return false;
        }

        constexpr uint32_t Escape{ 0x1B };
        constexpr uint32_t Left{ 0x25 };

        return chord.Key == RoutedKeys::Space || chord.Key == RoutedKeys::Enter || chord.Key == Escape ||
            (chord.Key >= Left && chord.Key <= RoutedKeys::Down) ||
            (!chord.Alt && chord.Key >= '1' && chord.Key <= '7') ||
            (!chord.Alt && chord.Key >= 'A' && chord.Key <= 'G');
    }

    // The keys the Key window keeps (MainWindowChordsKey.cpp): Space and Enter use the key or button
    // with focus, Esc closes the window, and the arrow keys move around the wheel and the pads, or,
    // with Alt, between key changes. Nothing with Ctrl or the Windows key.
    constexpr bool KeyPaneKeepsKey(_In_ KeyChord chord) noexcept
    {
        if (chord.Control || chord.Windows)
        {
            return false;
        }

        constexpr uint32_t Escape{ 0x1B };
        constexpr uint32_t Left{ 0x25 };

        return chord.Key == RoutedKeys::Space || chord.Key == RoutedKeys::Enter || chord.Key == Escape ||
            (chord.Key >= Left && chord.Key <= RoutedKeys::Down);
    }

    constexpr KeyRoute RouteKey(_In_ FocusState const& focus, _In_ KeyChord chord) noexcept
    {
        // A footswitch's keys. They type nothing, so they work in a box being typed in too.
        if (!chord.Control && !chord.Shift && !chord.Alt && !chord.Windows &&
            (chord.Key == RoutedKeys::F7 || chord.Key == RoutedKeys::F8))
        {
            return KeyRoute::SetlistStep;
        }

        if (focus.Area == FocusArea::StagePane && !StageKeepsKey(chord))
        {
            return KeyRoute::StageLeavesOut;
        }

        if (focus.Area == FocusArea::EventList)
        {
            if ((chord.Control && (chord.Key == 'A' || chord.Key == 'F')) ||
                chord.Key == RoutedKeys::Enter || chord.Key == RoutedKeys::Delete || chord.Key == RoutedKeys::F2 ||
                (!chord.Control && (chord.Key == RoutedKeys::Space ||
                    (chord.Key >= RoutedKeys::PageUp && chord.Key <= RoutedKeys::Down))))
            {
                return KeyRoute::FocusedPart;
            }
        }

        if (focus.Area == FocusArea::ChordsPane && ChordsPaneKeepsKey(chord))
        {
            return KeyRoute::FocusedPart;
        }

        if (focus.Area == FocusArea::KeyPane && KeyPaneKeepsKey(chord))
        {
            return KeyRoute::FocusedPart;
        }

        if (FocusedPartTakesKey(focus.Part, ToWindowKey(chord.Key), chord.Control, focus.PatternStepPickedByKeys) ||
            PartHoldsKey(focus.Part, chord))
        {
            return KeyRoute::FocusedPart;
        }

        return KeyRoute::Shortcut;
    }

    // Where the shortcut for a key comes from, once the key reaches rules 4 to 6.
    enum class ShortcutLayer : uint8_t
    {
        None,

        // One the person assigned. It replaces the default for that command.
        Assigned,

        // The Sequencer's documented shortcuts.
        Sequencer,

        // The docking shell's defaults. They come last: one that collides with a Sequencer
        // shortcut moves or ships unassigned.
        Docking,
    };

    constexpr ShortcutLayer PickShortcutLayer(_In_ bool assigned, _In_ bool sequencerDefault, _In_ bool dockingDefault) noexcept
    {
        if (assigned)
        {
            return ShortcutLayer::Assigned;
        }

        if (sequencerDefault)
        {
            return ShortcutLayer::Sequencer;
        }

        return dockingDefault ? ShortcutLayer::Docking : ShortcutLayer::None;
    }
}
