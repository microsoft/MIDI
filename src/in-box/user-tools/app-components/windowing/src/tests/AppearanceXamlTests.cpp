// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the appearance dictionary's XAML. A style once referenced a key the text didn't define
// yet, so XamlReader failed before the app's first window opened. Every generated text must be
// well-formed XML, define every key it references, write numbers the same in any locale, and define
// every App key the libraries' own styles reference.

#include "pch.h"

#include "Appearance.h"
#include "AppearanceXaml.h"
#include "StyleSourceChecks.h"

#include <clocale>
#include <regex>
#include <set>
#include <sstream>

#include <winrt/Windows.Data.Xml.Dom.h>

using namespace docking;
using docking::tests::DefinedKeys;
using docking::tests::ReferencedKeys;

namespace
{
    // WinUI's own keys a generated text may reference without defining (none today).
    std::set<std::wstring> const KnownWinUIKeys{
        L"SolidBackgroundFillColorBaseBrush", L"SolidBackgroundFillColorBaseAltBrush", L"TextFillColorPrimaryBrush",
        L"TextFillColorSecondaryBrush", L"DividerStrokeColorDefaultBrush", L"AccentFillColorDefaultBrush",
    };

    void CheckXaml(_In_ std::wstring const& xaml, _In_ wchar_t const* what)
    {
        WEX::Logging::Log::Comment(what);

        winrt::Windows::Data::Xml::Dom::XmlDocument document;
        bool parsed = true;

        try
        {
            document.LoadXml(xaml);
        }
        catch (winrt::hresult_error const&)
        {
            parsed = false;
        }

        VERIFY_IS_TRUE(parsed, L"well-formed XML");

        auto defined = DefinedKeys(xaml);

        for (auto const& key : ReferencedKeys(xaml))
        {
            VERIFY_IS_TRUE(defined.contains(key) || KnownWinUIKeys.contains(key), (L"defined: " + key).c_str());
        }

        // Numbers: an x:Double is one number, a Thickness four, with '.' for decimals in any locale.
        std::wregex number(LR"(^-?[0-9]+(\.[0-9]+)?$)");

        std::wregex valuePattern(LR"re(<(x:Double|Thickness|CornerRadius) x:Key="[^"]+">([^<]*)<)re");

        for (std::wsregex_iterator it(xaml.begin(), xaml.end(), valuePattern), end; it != end; ++it)
        {
            std::wstring value = (*it)[2].str();
            std::wstringstream parts(value);
            std::wstring part;
            int count = 0;

            while (std::getline(parts, part, L','))
            {
                VERIFY_IS_TRUE(std::regex_match(part, number), (L"number: " + value).c_str());
                count++;
            }

            VERIFY_ARE_EQUAL((*it)[1].str() == L"Thickness" ? 4 : 1, count);
        }
    }

    std::vector<std::pair<std::wstring, Appearance>> Samples()
    {
        std::vector<std::pair<std::wstring, Appearance>> out;
        out.emplace_back(L"defaults", Appearance{});

        for (auto d : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            Appearance a;
            a.density = d;
            out.emplace_back(std::wstring(L"density ") + DensityKey(d), a);
        }

        Appearance fonts;
        fonts.Font(FontPlace::Environment) = { L"Fira & <Code> \"Mono\" 'x'", 15.5 };
        fonts.Font(FontPlace::Tabs) = { L"Bahnschrift", 9 };
        fonts.Font(FontPlace::Menus).size = 11.25;
        fonts.cornerRadius = 0;
        fonts.paneSpacing = 12;
        fonts.panes[L"app:browser"] = PaneLook{ L"Consolas", 11, 9, 0xFFE8A33D, Density::Max };
        fonts.panes[L"settings:*"].tabTitleSize = 9;
        out.emplace_back(L"fonts and pane overrides", fonts);
        return out;
    }
}

class AppearanceXamlTests : public WEX::TestClass<AppearanceXamlTests>
{
public:
    TEST_CLASS(AppearanceXamlTests);

    TEST_METHOD(EveryGeneratedTextIsWellFormedAndDefinesWhatItUses)
    {
        for (auto const& [name, a] : Samples())
        {
            CheckXaml(AppearanceResourcesXaml(a), (L"app: " + name).c_str());

            for (std::wstring pane : { L"app:browser", L"settings:fonts", L"tracks" })
            {
                CheckXaml(AppearanceResourcesXaml(a, &pane), (L"pane " + pane + L": " + name).c_str());
            }
        }
    }

    TEST_METHOD(KeysAreUniqueAndFontNamesEscaped)
    {
        for (auto const& [name, a] : Samples())
        {
            std::set<std::wstring> seen;

            for (auto const& e : AppearanceEntries(a))
            {
                VERIFY_IS_TRUE(seen.insert(e.key).second, (name + L": duplicate " + e.key).c_str());
            }
        }

        Appearance a;
        a.Font(FontPlace::Environment).family = L"A & B <C>";
        auto xaml = AppearanceResourcesXaml(a);
        VERIFY_IS_TRUE(xaml.find(L"A &amp; B &lt;C&gt;") != std::wstring::npos);
        VERIFY_IS_TRUE(xaml.find(L"A & B") == std::wstring::npos);
    }

    TEST_METHOD(NumbersDontFollowTheLocale)
    {
        Appearance a;
        a.Font(FontPlace::Menus).size = 11.5;
        auto before = AppearanceResourcesXaml(a);

        auto old = std::locale::global(std::locale("de-DE"));
        std::string oldC = std::setlocale(LC_ALL, nullptr);
        std::setlocale(LC_ALL, "de-DE");
        auto german = AppearanceResourcesXaml(a);
        std::setlocale(LC_ALL, oldC.c_str());
        std::locale::global(old);

        VERIFY_ARE_EQUAL(before, german);
        VERIFY_IS_TRUE(german.find(L">11.5<") != std::wstring::npos);
    }

    TEST_METHOD(MenuStylesOnlyInTheAppDictionary)
    {
        std::wstring pane = L"app:browser";
        VERIFY_IS_TRUE(AppearanceResourcesXaml(Appearance{}).find(L"<Style") != std::wstring::npos);
        VERIFY_IS_TRUE(ReferencedKeys(AppearanceResourcesXaml(Appearance{})).contains(L"AppMenuFontSize"));
        VERIFY_IS_TRUE(AppearanceResourcesXaml(Appearance{}, &pane).find(L"<Style") == std::wstring::npos);
    }

    TEST_METHOD(FieldHeadersAreOneSizeUnderPaneTextWithAFloor)
    {
        auto headerSize = [](Appearance const& a) -> std::wstring
            {
                for (auto const& e : AppearanceEntries(a))
                {
                    if (e.key == L"AppFieldHeaderFontSize") return e.value;
                }
                return L"missing";
            };

        Appearance a;
        a.Font(FontPlace::PaneText).size = 16;
        VERIFY_ARE_EQUAL(std::wstring(L"15"), headerSize(a));

        a.Font(FontPlace::PaneText).size = 8;
        a.Clamp();
        VERIFY_IS_TRUE(std::stod(headerSize(a)) >= 9.0);

        VERIFY_IS_TRUE(ReferencedKeys(AppearanceResourcesXaml(Appearance{})).contains(L"AppFieldHeaderFontSize"));
    }

    // Every field gets the header template, including fields with no header. Anything in it that
    // takes room without text (a TextBlock, a margin or padding) would put an empty row on top of
    // each unlabeled field and squash fixed-height ones, as an earlier template did.
    TEST_METHOD(FieldHeaderTemplatesTakeNoRoomWithoutAHeader)
    {
        auto xaml = AppearanceResourcesXaml(Appearance{});

        for (auto key : { L"AppFieldHeaderTemplate", L"AppToggleHeaderTemplate", L"AppRadioButtonsHeaderTemplate" })
        {
            auto start = xaml.find(std::wstring(L"<DataTemplate x:Key=\"") + key + L"\"");
            VERIFY_IS_TRUE(start != std::wstring::npos, key);
            auto end = xaml.find(L"</DataTemplate>", start);
            VERIFY_IS_TRUE(end != std::wstring::npos, key);
            auto body = xaml.substr(start, end - start);

            VERIFY_IS_TRUE(body.find(L"TextBlock") == std::wstring::npos, key);
            VERIFY_IS_TRUE(body.find(L"Margin") == std::wstring::npos, key);
            VERIFY_IS_TRUE(body.find(L"Padding") == std::wstring::npos, key);
            VERIFY_IS_TRUE(body.find(L"Spacing") == std::wstring::npos, key);
        }

        // The gap moved into the templates, so WinUI's own header margins must be gone.
        for (auto key : { L"TextBoxTopHeaderMargin", L"PasswordBoxTopHeaderMargin", L"ComboBoxTopHeaderMargin", L"ToggleSwitchTopHeaderMargin" })
        {
            VERIFY_IS_TRUE(xaml.find(std::wstring(L"<Thickness x:Key=\"") + key + L"\">0,0,0,0</Thickness>") != std::wstring::npos, key);
        }

        for (auto type : { L"TextBox", L"PasswordBox", L"ComboBox", L"NumberBox", L"ToggleSwitch", L"RadioButtons" })
        {
            auto style = xaml.find(std::wstring(L"<Style TargetType=\"") + type + L"\">");
            VERIFY_IS_TRUE(style != std::wstring::npos, type);
            VERIFY_IS_TRUE(xaml.find(L"HeaderTemplate", style) < xaml.find(L"</Style>", style), type);
        }
    }

    // This folder's libraries' styles read App keys with {ThemeResource}; every one must be in the
    // generated dictionary, or a style could fail to load the way the appearance dictionary once did.
    TEST_METHOD(LibraryStylesOnlyUseKeysTheDictionaryDefines)
    {
        tests::CheckStylesUseDefinedKeys(tests::WindowingSourceRoot(), { L"view\\DockResources.cpp" });
    }
};
