// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Shortcut text: key names, ToText, and ParseShortcut. See Shortcuts.h.

#include "pch.h"
#include "Shortcuts.h"
#include "CommandKitText.h"

#include <cwctype>

namespace commandkit
{
    namespace
    {
        struct NamedKey
        {
            uint16_t key;
            wchar_t const* name;
            wchar_t const* resource = nullptr; // the key for the name people read, in CommandKit.resw
        };

        constexpr NamedKey NamedKeys[] = {
            { VK_BACK, L"Backspace", L"KeyBackspace" },
            { VK_TAB, L"Tab", L"KeyTab" },
            { VK_CLEAR, L"Clear", L"KeyClear" },
            { VK_RETURN, L"Enter", L"KeyEnter" },
            { VK_PAUSE, L"Pause", L"KeyPause" },
            { VK_CAPITAL, L"Caps Lock", L"KeyCapsLock" },
            { VK_ESCAPE, L"Esc", L"KeyEsc" },
            { VK_SPACE, L"Space", L"KeySpace" },
            { VK_PRIOR, L"Page Up", L"KeyPageUp" },
            { VK_NEXT, L"Page Down", L"KeyPageDown" },
            { VK_END, L"End", L"KeyEnd" },
            { VK_HOME, L"Home", L"KeyHome" },
            { VK_LEFT, L"Left", L"KeyLeft" },
            { VK_UP, L"Up", L"KeyUp" },
            { VK_RIGHT, L"Right", L"KeyRight" },
            { VK_DOWN, L"Down", L"KeyDown" },
            { VK_SNAPSHOT, L"Print Screen", L"KeyPrintScreen" },
            { VK_INSERT, L"Insert", L"KeyInsert" },
            { VK_DELETE, L"Delete", L"KeyDelete" },
            { VK_APPS, L"Apps", L"KeyApps" },
            { VK_MULTIPLY, L"Num *", L"KeyNumMultiply" },
            { VK_ADD, L"Num +", L"KeyNumAdd" },
            { VK_SUBTRACT, L"Num -", L"KeyNumSubtract" },
            { VK_DECIMAL, L"Num .", L"KeyNumDecimal" },
            { VK_DIVIDE, L"Num /", L"KeyNumDivide" },
            { VK_NUMLOCK, L"Num Lock", L"KeyNumLock" },
            { VK_SCROLL, L"Scroll Lock", L"KeyScrollLock" },
            { VK_BROWSER_BACK, L"Browser Back", L"KeyBrowserBack" },
            { VK_BROWSER_FORWARD, L"Browser Forward", L"KeyBrowserForward" },
            { VK_VOLUME_MUTE, L"Volume Mute", L"KeyVolumeMute" },
            { VK_VOLUME_DOWN, L"Volume Down", L"KeyVolumeDown" },
            { VK_VOLUME_UP, L"Volume Up", L"KeyVolumeUp" },
            { VK_MEDIA_NEXT_TRACK, L"Next Track", L"KeyNextTrack" },
            { VK_MEDIA_PREV_TRACK, L"Previous Track", L"KeyPreviousTrack" },
            { VK_MEDIA_STOP, L"Stop", L"KeyStop" },
            { VK_MEDIA_PLAY_PAUSE, L"Play/Pause", L"KeyPlayPause" },
            { VK_OEM_1, L"Semicolon", L"KeySemicolon" },
            { VK_OEM_PLUS, L"Plus", L"KeyPlus" },
            { VK_OEM_COMMA, L"Comma", L"KeyComma" },
            { VK_OEM_MINUS, L"Minus", L"KeyMinus" },
            { VK_OEM_PERIOD, L"Period", L"KeyPeriod" },
            { VK_OEM_2, L"Slash", L"KeySlash" },
            { VK_OEM_3, L"Backtick", L"KeyBacktick" },
            { VK_OEM_4, L"Open bracket", L"KeyOpenBracket" },
            { VK_OEM_5, L"Backslash", L"KeyBackslash" },
            { VK_OEM_6, L"Close bracket", L"KeyCloseBracket" },
            { VK_OEM_7, L"Quote", L"KeyQuote" },
        };

        // Other names people type for the same keys. Compared after Normalize.
        constexpr NamedKey OtherNames[] = {
            { VK_ESCAPE, L"escape" },
            { VK_RETURN, L"return" },
            { VK_DELETE, L"del" },
            { VK_INSERT, L"ins" },
            { VK_PRIOR, L"pgup" },
            { VK_NEXT, L"pgdn" },
            { VK_APPS, L"menu" },
            { VK_SNAPSHOT, L"prtsc" },
            { VK_CAPITAL, L"capslock" },
        };

        // Lowercase, with no spaces, so "Page Down", "page down" and "PageDown" all match.
        std::wstring Normalize(_In_ std::wstring_view text)
        {
            std::wstring out;
            out.reserve(text.size());

            for (wchar_t c : text)
            {
                if (c != L' ' && c != L'\t')
                {
                    out.push_back(static_cast<wchar_t>(towlower(c)));
                }
            }

            return out;
        }

        std::wstring_view Trim(_In_ std::wstring_view text)
        {
            while (!text.empty() && (text.front() == L' ' || text.front() == L'\t'))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && (text.back() == L' ' || text.back() == L'\t'))
            {
                text.remove_suffix(1);
            }

            return text;
        }

        uint8_t ModifierFromName(_In_ std::wstring const& name)
        {
            if (name == L"ctrl" || name == L"control")
            {
                return Ctrl;
            }

            if (name == L"shift")
            {
                return Shift;
            }

            if (name == L"alt")
            {
                return Alt;
            }

            if (name == L"win" || name == L"windows")
            {
                return Win;
            }

            // The names in the app's language, as DisplayText writes them.
            for (auto [modifier, resource] : { std::pair{ Ctrl, L"ModifierCtrl" }, std::pair{ Shift, L"ModifierShift" }, std::pair{ Alt, L"ModifierAlt" }, std::pair{ Win, L"ModifierWin" } })
            {
                if (Normalize(text::Get(resource)) == name)
                {
                    return modifier;
                }
            }

            return None;
        }

        std::optional<uint16_t> KeyFromName(_In_ std::wstring const& name)
        {
            if (name.empty())
            {
                return std::nullopt;
            }

            for (auto const& other : OtherNames)
            {
                if (name == other.name)
                {
                    return other.key;
                }
            }

            // Checking every code against its own name keeps parsing the exact reverse of KeyName,
            // and then of DisplayKeyName.
            for (uint16_t key = 1; key < 255; key++)
            {
                if (Normalize(KeyName(key)) == name)
                {
                    return key;
                }
            }

            for (uint16_t key = 1; key < 255; key++)
            {
                if (Normalize(DisplayKeyName(key)) == name)
                {
                    return key;
                }
            }

            return std::nullopt;
        }

        std::optional<KeyChord> ParseChord(_In_ std::wstring_view text)
        {
            uint8_t modifiers = None;
            std::wstring_view rest = Trim(text);

            // Take "Ctrl+", "Shift+" and so on off the front. What's left is the key's name,
            // which can have a "+" of its own ("Num +").
            for (;;)
            {
                auto plus = rest.find(L'+');

                if (plus == std::wstring_view::npos || plus == 0)
                {
                    break;
                }

                uint8_t modifier = ModifierFromName(Normalize(rest.substr(0, plus)));

                if (modifier == None)
                {
                    break;
                }

                if ((modifiers & modifier) != 0)
                {
                    return std::nullopt;
                }

                modifiers = static_cast<uint8_t>(modifiers | modifier);
                rest = Trim(rest.substr(plus + 1));
            }

            auto key = KeyFromName(Normalize(rest));

            if (!key || IsModifierKey(*key))
            {
                return std::nullopt;
            }

            return KeyChord{ *key, modifiers };
        }
    }

    _Use_decl_annotations_
    bool IsModifierKey(uint16_t key)
    {
        switch (key)
        {
        case VK_SHIFT:
        case VK_CONTROL:
        case VK_MENU:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
            return true;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    std::wstring KeyName(uint16_t key)
    {
        if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
        {
            return std::wstring(1, static_cast<wchar_t>(key));
        }

        if (key >= VK_F1 && key <= VK_F24)
        {
            return L"F" + std::to_wstring(key - VK_F1 + 1);
        }

        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        {
            return L"Num " + std::to_wstring(key - VK_NUMPAD0);
        }

        for (auto const& named : NamedKeys)
        {
            if (named.key == key)
            {
                return named.name;
            }
        }

        return L"Key " + std::to_wstring(key);
    }

    _Use_decl_annotations_
    std::wstring ToText(KeyChord chord)
    {
        std::wstring text;

        if (chord.modifiers & Ctrl)
        {
            text += L"Ctrl+";
        }

        if (chord.modifiers & Shift)
        {
            text += L"Shift+";
        }

        if (chord.modifiers & Alt)
        {
            text += L"Alt+";
        }

        if (chord.modifiers & Win)
        {
            text += L"Win+";
        }

        return text + KeyName(chord.key);
    }

    _Use_decl_annotations_
    std::wstring ToText(Shortcut const& shortcut)
    {
        std::wstring text;

        for (auto const& chord : shortcut.chords)
        {
            if (!text.empty())
            {
                text += L", ";
            }

            text += ToText(chord);
        }

        return text;
    }

    _Use_decl_annotations_
    std::wstring DisplayKeyName(uint16_t key)
    {
        if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
        {
            return std::wstring(1, static_cast<wchar_t>(key));
        }

        if (key >= VK_F1 && key <= VK_F24)
        {
            return text::Format(L"KeyFunction", { std::to_wstring(key - VK_F1 + 1) });
        }

        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        {
            return text::Format(L"KeyNumberPad", { std::to_wstring(key - VK_NUMPAD0) });
        }

        for (auto const& named : NamedKeys)
        {
            if (named.key == key)
            {
                return text::Get(named.resource);
            }
        }

        return text::Format(L"KeyCode", { std::to_wstring(key) });
    }

    _Use_decl_annotations_
    std::wstring DisplayText(KeyChord chord)
    {
        std::wstring out = DisplayKeyName(chord.key);

        // Built from the key out, so the first modifier ends up first: Ctrl+Shift+Alt+Win+key.
        for (auto [modifier, resource] : { std::pair{ Win, L"ModifierWin" }, std::pair{ Alt, L"ModifierAlt" }, std::pair{ Shift, L"ModifierShift" }, std::pair{ Ctrl, L"ModifierCtrl" } })
        {
            if (chord.modifiers & modifier)
            {
                out = text::Format(L"ShortcutModifier", { text::Get(resource), out });
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::wstring DisplayText(Shortcut const& shortcut)
    {
        std::wstring out;

        for (auto const& chord : shortcut.chords)
        {
            out = out.empty() ? DisplayText(chord) : text::Format(L"ShortcutTwoChords", { out, DisplayText(chord) });
        }

        return out;
    }

    _Use_decl_annotations_
    std::optional<Shortcut> ParseShortcut(std::wstring_view text)
    {
        Shortcut shortcut;

        for (;;)
        {
            auto comma = text.find(L',');
            auto chord = ParseChord(text.substr(0, comma));

            if (!chord || shortcut.chords.size() == 2)
            {
                return std::nullopt;
            }

            shortcut.chords.push_back(*chord);

            if (comma == std::wstring_view::npos)
            {
                return shortcut;
            }

            text.remove_prefix(comma + 1);
        }
    }
}
