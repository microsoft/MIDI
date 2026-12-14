// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keyboard shortcuts: a key chord (a key plus the modifier keys held with it), and a shortcut made
// of one chord or two in a row (like Visual Studio's "Ctrl+K, Ctrl+M"). Shortcuts turn into the
// text people read ("Ctrl+Shift+M") and back again, which is also how they're saved.

#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace commandkit
{
    // Bit flags; a chord's modifiers are any of these joined with |.
    enum Modifiers : uint8_t
    {
        None = 0,
        Ctrl = 1,
        Alt = 2,
        Shift = 4,
        Win = 8,
    };

    struct KeyChord
    {
        uint16_t key = 0; // Win32 virtual-key code (VK_F6, 'M', VK_OEM_MINUS, ...)
        uint8_t modifiers = None;

        friend bool operator==(KeyChord const&, KeyChord const&) = default;
        friend auto operator<=>(KeyChord const&, KeyChord const&) = default;
    };

    struct Shortcut
    {
        std::vector<KeyChord> chords; // one chord, or two pressed one after the other

        friend bool operator==(Shortcut const&, Shortcut const&) = default;
        friend auto operator<=>(Shortcut const&, Shortcut const&) = default;
    };

    // Modifiers always come in the order Ctrl, Shift, Alt, Win, then the key: "Ctrl+Shift+M",
    // "Shift+Alt+Enter", "Ctrl+Page Down". Two chords are joined with ", ". A key with no name
    // here is written as "Key 233" (its virtual-key code). This is the English text that shortcuts
    // are saved as, and it's the same in every language.
    std::wstring ToText(_In_ KeyChord chord);
    std::wstring ToText(_In_ Shortcut const& shortcut);

    // The name of a key on its own ("Page Down", "F6", "Minus"), without modifiers, in English.
    std::wstring KeyName(_In_ uint16_t key);

    // The same as ToText and KeyName, with the key names in the app's language. Use these for
    // text people read; use ToText for text that's saved.
    std::wstring DisplayText(_In_ KeyChord chord);
    std::wstring DisplayText(_In_ Shortcut const& shortcut);
    std::wstring DisplayKeyName(_In_ uint16_t key);

    // The reverse of ToText, and of DisplayText too. Case doesn't matter, spaces around "+" and
    // "," don't matter, the modifiers can come in any order, and a few other common names work too
    // ("Control", "Escape", "Return", "Del", "PgDn"). Returns nothing for text that isn't one or
    // two chords.
    std::optional<Shortcut> ParseShortcut(_In_ std::wstring_view text);

    // True for Shift, Ctrl, Alt, and the Windows keys themselves (left, right, or either), which
    // can't be a shortcut's key.
    bool IsModifierKey(_In_ uint16_t key);
}
