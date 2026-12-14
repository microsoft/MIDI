// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for shortcut text: every key's name, ToText and ParseShortcut giving each other back
// exactly, other spellings people type, and text that isn't a shortcut.

#include "pch.h"

#include "Shortcuts.h"

using namespace commandkit;

namespace
{
    KeyChord Chord(_In_ uint16_t key, _In_ uint8_t modifiers = None)
    {
        return KeyChord{ key, modifiers };
    }

    void VerifyText(_In_ wchar_t const* expected, _In_ std::wstring const& actual)
    {
        if (actual != expected)
        {
            WEX::Logging::Log::Comment(WEX::Common::String().Format(L"expected \"%s\", got \"%s\"", expected, actual.c_str()));
        }

        VERIFY_IS_TRUE(actual == expected);
    }

    void VerifyParses(_In_ wchar_t const* text, _In_ Shortcut const& expected)
    {
        auto parsed = ParseShortcut(text);

        if (!parsed || *parsed != expected)
        {
            WEX::Logging::Log::Comment(WEX::Common::String().Format(L"\"%s\" didn't read as \"%s\"", text, ToText(expected).c_str()));
        }

        VERIFY_IS_TRUE(parsed.has_value() && *parsed == expected);
    }
}

class ShortcutTests : public WEX::TestClass<ShortcutTests>
{
public:
    TEST_CLASS(ShortcutTests);

    TEST_METHOD(KeysReadTheWayWindowsWritesThem)
    {
        VerifyText(L"Ctrl+Shift+M", ToText(Chord('M', Ctrl | Shift)));
        VerifyText(L"Alt+Minus", ToText(Chord(VK_OEM_MINUS, Alt)));
        VerifyText(L"Shift+Alt+Enter", ToText(Chord(VK_RETURN, Alt | Shift)));
        VerifyText(L"Ctrl+Page Down", ToText(Chord(VK_NEXT, Ctrl)));
        VerifyText(L"F6", ToText(Chord(VK_F6)));
        VerifyText(L"Ctrl+Alt+1", ToText(Chord('1', Alt | Ctrl)));
        VerifyText(L"Ctrl+Shift+Alt+Win+F24", ToText(Chord(VK_F24, Win | Alt | Shift | Ctrl)));
        VerifyText(L"Num 7", ToText(Chord(VK_NUMPAD7)));
        VerifyText(L"Num +", ToText(Chord(VK_ADD)));
        VerifyText(L"Backtick", ToText(Chord(VK_OEM_3)));
        VerifyText(L"Open bracket", ToText(Chord(VK_OEM_4)));
        VerifyText(L"Apps", ToText(Chord(VK_APPS)));
        VerifyText(L"Esc", ToText(Chord(VK_ESCAPE)));
        VerifyText(L"Key 226", ToText(Chord(VK_OEM_102)));
        VerifyText(L"Ctrl+K, Ctrl+M", ToText(Shortcut{ { Chord('K', Ctrl), Chord('M', Ctrl) } }));
        VerifyText(L"", ToText(Shortcut{}));
    }

    TEST_METHOD(EveryKeyWithEveryModifierReadsBackExactly)
    {
        int checked = 0;

        for (uint16_t key = 1; key < 255; key++)
        {
            if (IsModifierKey(key))
            {
                continue;
            }

            for (uint8_t modifiers = 0; modifiers < 16; modifiers++)
            {
                Shortcut shortcut{ { Chord(key, modifiers) } };
                auto text = ToText(shortcut);
                auto parsed = ParseShortcut(text);

                if (!parsed || *parsed != shortcut || ToText(*parsed) != text)
                {
                    WEX::Logging::Log::Comment(WEX::Common::String().Format(L"\"%s\" didn't read back", text.c_str()));
                }

                VERIFY_IS_TRUE(parsed.has_value() && *parsed == shortcut && ToText(*parsed) == text);
                checked++;
            }
        }

        VERIFY_IS_GREATER_THAN(checked, 3000);
    }

    TEST_METHOD(TwoChordShortcutsReadBackExactly)
    {
        std::vector<Shortcut> shortcuts = {
            { { Chord('K', Ctrl), Chord('M', Ctrl) } },
            { { Chord('K', Ctrl), Chord('C') } },
            { { Chord(VK_ADD, Ctrl), Chord(VK_SUBTRACT, Shift) } },
            { { Chord(VK_OEM_COMMA, Alt), Chord(VK_OEM_PERIOD, Ctrl | Alt) } },
            { { Chord(VK_F5, Win), Chord(VK_DECIMAL, Shift) } },
        };

        for (auto const& shortcut : shortcuts)
        {
            auto text = ToText(shortcut);
            auto parsed = ParseShortcut(text);
            VERIFY_IS_TRUE(parsed.has_value() && *parsed == shortcut && ToText(*parsed) == text);
        }
    }

    TEST_METHOD(ReadingIgnoresCaseOrderAndSpaces)
    {
        VerifyParses(L"control+shift+m", Shortcut{ { Chord('M', Ctrl | Shift) } });
        VerifyParses(L"Shift+Ctrl+M", Shortcut{ { Chord('M', Ctrl | Shift) } });
        VerifyParses(L"  ALT + minus ", Shortcut{ { Chord(VK_OEM_MINUS, Alt) } });
        VerifyParses(L"Escape", Shortcut{ { Chord(VK_ESCAPE) } });
        VerifyParses(L"ctrl+pagedown", Shortcut{ { Chord(VK_NEXT, Ctrl) } });
        VerifyParses(L"Return", Shortcut{ { Chord(VK_RETURN) } });
        VerifyParses(L"Menu", Shortcut{ { Chord(VK_APPS) } });
        VerifyParses(L"Ctrl+Num+", Shortcut{ { Chord(VK_ADD, Ctrl) } });
        VerifyParses(L"Ctrl+K,Ctrl+M", Shortcut{ { Chord('K', Ctrl), Chord('M', Ctrl) } });
        VerifyParses(L"Key 226", Shortcut{ { Chord(VK_OEM_102) } });
    }

    TEST_METHOD(TextThatIsNotAShortcutIsRejected)
    {
        wchar_t const* garbage[] = {
            L"",
            L" ",
            L"Ctrl+",
            L"Ctrl+Nope",
            L"Ctrl",
            L"Ctrl+Ctrl+A",
            L"Ctrl+K, Ctrl+M, Ctrl+N",
            L"Ctrl+K,",
            L",",
            L"+",
            L"Ctrl++",
            L"Key 17",
            L"Key 0",
            L"Hyper+A",
            L"AB",
        };

        for (auto text : garbage)
        {
            if (ParseShortcut(text))
            {
                WEX::Logging::Log::Comment(WEX::Common::String().Format(L"\"%s\" was read as a shortcut", text));
            }

            VERIFY_IS_FALSE(ParseShortcut(text).has_value());
        }
    }

    TEST_METHOD(ChordsAndShortcutsCompare)
    {
        VERIFY_IS_TRUE(Chord('A', Ctrl) == Chord('A', Ctrl));
        VERIFY_IS_FALSE(Chord('A', Ctrl) == Chord('A', Alt));
        VERIFY_IS_TRUE(Chord('A', Alt) < Chord('B'));
        VERIFY_IS_TRUE(Chord('A', Ctrl) < Chord('A', Alt));

        Shortcut one{ { Chord('K', Ctrl) } };
        Shortcut two{ { Chord('K', Ctrl), Chord('M', Ctrl) } };
        VERIFY_IS_TRUE(one < two);
        VERIFY_IS_FALSE(one == two);
        VERIFY_IS_TRUE(two == (Shortcut{ { Chord('K', Ctrl), Chord('M', Ctrl) } }));
    }
};
