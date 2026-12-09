// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for CommandKit's text: filling in {0}, keys that can't be found, the .resw copied next to
// the test binary, and key names in another language reading back as the same shortcut.

#include "pch.h"

#include "Shortcuts.h"
#include "Strings.h"

#include <map>

using namespace commandkit;

namespace
{
    // Puts the default lookup back when a test ends, even if it fails.
    struct LookupReset
    {
        ~LookupReset()
        {
            strings::SetLookup({});
        }
    };
}

class StringsTests : public WEX::TestClass<StringsTests>
{
public:
    TEST_CLASS(StringsTests);

    TEST_METHOD(FillPutsArgsInPlace)
    {
        VERIFY_ARE_EQUAL(std::wstring(L"Move B to A"), strings::Fill(L"Move {1} to {0}", { L"A", L"B" }));
        VERIFY_ARE_EQUAL(std::wstring(L"{0} stays, A goes in"), strings::Fill(L"{{0}} stays, {0} goes in", { L"A" }));
        VERIFY_ARE_EQUAL(std::wstring(L"{5} has nothing to fill it"), strings::Fill(L"{5} has nothing to fill it", { L"A" }));
    }

    TEST_METHOD(MissingKeysComeBackAsTheKey)
    {
        VERIFY_ARE_EQUAL(std::wstring(L"NoSuchKey"), strings::Get(strings::Map, L"NoSuchKey"));
        VERIFY_ARE_EQUAL(std::wstring(L"NoSuchKey"), strings::Get(L"NoSuchMap", L"NoSuchKey"));
    }

    TEST_METHOD(TheReswNextToTheBinaryIsRead)
    {
        VERIFY_IS_FALSE(strings::DefaultReswFolder().empty());
        VERIFY_ARE_EQUAL(std::wstring(L"Canceled."), strings::Get(strings::Map, L"Canceled"));
        VERIFY_ARE_EQUAL(std::wstring(L"Run failed."), strings::Format(strings::Map, L"Failed", { L"Run" }));
    }

    TEST_METHOD(FormatCountPicksOneOrMany)
    {
        LookupReset reset;
        std::map<std::wstring, std::wstring> table{ { L"One", L"1 pane" }, { L"Many", L"{0} panes" } };
        strings::SetLookup([table](std::wstring_view, std::wstring_view key) -> std::optional<std::wstring>
        {
            auto found = table.find(std::wstring(key));
            return found == table.end() ? std::nullopt : std::optional<std::wstring>(found->second);
        });

        VERIFY_ARE_EQUAL(std::wstring(L"1 pane"), strings::FormatCount(L"Test", L"One", L"Many", 1));
        VERIFY_ARE_EQUAL(std::wstring(L"3 panes"), strings::FormatCount(L"Test", L"One", L"Many", 3));
        VERIFY_ARE_EQUAL(std::wstring(L"0 panes"), strings::FormatCount(L"Test", L"One", L"Many", 0));
    }

    TEST_METHOD(DisplayTextIsToTextInEnglish)
    {
        for (auto shortcut : { Shortcut{ { KeyChord{ VK_NEXT, Ctrl | Shift } } }, Shortcut{ { KeyChord{ 'K', Ctrl }, KeyChord{ VK_F6, Alt | Win } } },
                 Shortcut{ { KeyChord{ VK_NUMPAD3 } } }, Shortcut{ { KeyChord{ VK_OEM_102 } } }, Shortcut{ { KeyChord{ VK_ADD, Alt } } } })
        {
            VERIFY_ARE_EQUAL(ToText(shortcut), DisplayText(shortcut));
        }
    }

    TEST_METHOD(TranslatedKeyNamesReadBack)
    {
        LookupReset reset;
        strings::SetLookup([](std::wstring_view map, std::wstring_view key) -> std::optional<std::wstring>
        {
            if (map != strings::Map)
            {
                return std::nullopt;
            }

            if (key == L"ModifierCtrl") return L"Strg";
            if (key == L"ModifierShift") return L"Umschalt";
            if (key == L"KeyPageDown") return L"Bild ab";
            if (key == L"KeyNumberPad") return L"Ziffernblock {0}";
            if (key == L"ShortcutModifier") return L"{0}+{1}";
            if (key == L"ShortcutTwoChords") return L"{0}, {1}";
            return std::nullopt;
        });

        Shortcut shortcut{ { KeyChord{ VK_NEXT, Ctrl | Shift }, KeyChord{ VK_NUMPAD4 } } };
        VERIFY_ARE_EQUAL(std::wstring(L"Strg+Umschalt+Bild ab, Ziffernblock 4"), DisplayText(shortcut));
        VERIFY_ARE_EQUAL(std::wstring(L"Ctrl+Shift+Page Down, Num 4"), ToText(shortcut));

        auto parsed = ParseShortcut(DisplayText(shortcut));
        VERIFY_IS_TRUE(parsed.has_value() && *parsed == shortcut);

        parsed = ParseShortcut(ToText(shortcut));
        VERIFY_IS_TRUE(parsed.has_value() && *parsed == shortcut);
    }
};
