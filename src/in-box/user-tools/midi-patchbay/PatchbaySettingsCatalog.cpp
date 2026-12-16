// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbaySettingsCatalog.h"

#include "PatchbayAutomation.h"
#include "PatchbayCommands.h"

#include <array>
#include <utility>

namespace midipatchbay::settings
{
    namespace
    {
        using commandkit::Value;
        using settingskit::Kind;

        constexpr std::array<wchar_t const*, 3> ThemeWords{ L"system", L"light", L"dark" };
        constexpr std::array<wchar_t const*, 3> BackdropWords{ L"solid", L"mica", L"acrylic" };
        constexpr std::array<wchar_t const*, 3> StepsViewWords{ L"smallIcons", L"largeIcons", L"list" };

        struct AreaText
        {
            wchar_t const* Id;
            wchar_t const* TitleKey;
            wchar_t const* Glyph;
        };

        struct TabText
        {
            wchar_t const* Id;
            wchar_t const* Area;
            wchar_t const* TitleKey;
            wchar_t const* Custom;
        };

        constexpr AreaText Areas[]{
            { settingsids::GeneralArea, L"SettingsAreaGeneral", L"\uE713" },
            { settingsids::AppearanceArea, L"SettingsAreaAppearance", L"\uE790" },
            { settingsids::KeyboardArea, L"SettingsAreaKeyboard", L"\uE765" },
            { settingsids::AssistanceArea, L"SettingsAreaAssistance", L"\uE897" },
        };

        constexpr TabText Tabs[]{
            { settingsids::StartupTab, settingsids::GeneralArea, L"SettingsTabStartup", L"" },
            { settingsids::EditingTab, settingsids::GeneralArea, L"SettingsTabEditing", L"" },
            { settingsids::WindowTab, settingsids::AppearanceArea, L"SettingsTabWindow", L"" },
            { settingsids::ValuesTab, settingsids::AppearanceArea, L"SettingsTabValues", settingsids::ValuesPage },
            { settingsids::MiddleCTab, settingsids::AppearanceArea, L"SettingsTabMiddleC", settingsids::MiddleCPage },
            { settingsids::ShortcutsTab, settingsids::KeyboardArea, L"SettingsTabShortcuts", settingsids::ShortcutsPage },
            { settingsids::ScriptCommandsTab, settingsids::AssistanceArea, L"SettingsTabScriptCommands", L"" },
            { settingsids::McpTab, settingsids::AssistanceArea, L"SettingsTabMcp", settingsids::McpPage },
            { settingsids::McpCommandsTab, settingsids::AssistanceArea, L"SettingsTabMcpCommands", L"" },
        };

        struct SwitchText
        {
            wchar_t const* Id;
            wchar_t const* Tab;
            wchar_t const* LabelKey;
            wchar_t const* DescriptionKey;
            bool Default;
        };

        // The defaults match AppSettings, so a reset puts back what a new install has.
        constexpr SwitchText StartupSwitches[]{
            { settingsids::StartWithWindows, settingsids::StartupTab, L"SettingStartWithWindows", L"SettingStartWithWindowsHint", false },
            { settingsids::StartMinimized, settingsids::StartupTab, L"SettingStartMinimized", L"SettingStartMinimizedHint", false },
            { settingsids::ActivateSavedPatches, settingsids::StartupTab, L"SettingActivateAtStartup", L"SettingActivateAtStartupHint", true },
            { settingsids::MinimizeToNotificationArea, settingsids::StartupTab, L"SettingNotificationArea", L"SettingNotificationAreaHint", false },
        };

        constexpr SwitchText EditingSwitches[]{
            { settingsids::WarnAboutLoops, settingsids::EditingTab, L"SettingWarnAboutLoops", L"SettingWarnAboutLoopsHint", true },
            { settingsids::ConfirmCanvasRemove, settingsids::EditingTab, L"SettingConfirmCanvasRemove", L"SettingConfirmCanvasRemoveHint", true },
            { settingsids::ShowAllFonts, settingsids::EditingTab, L"SettingShowAllFonts", L"SettingShowAllFontsHint", false },
            { settingsids::ShowAssistant, settingsids::EditingTab, L"SettingAssistant", L"SettingAssistantHint", true },
        };

        void AddSwitch(
            _Inout_ settingskit::Catalog& catalog,
            _In_ std::function<std::wstring(std::wstring const&)> const& text,
            _In_ SwitchText const& row)
        {
            settingskit::Setting setting{};
            setting.id = row.Id;
            setting.tab = row.Tab;
            setting.label = text(row.LabelKey);
            setting.description = text(row.DescriptionKey);
            setting.kind = Kind::Switch;
            setting.defaultValue = Value(row.Default);
            catalog.AddSetting(std::move(setting));
        }

        settingskit::Choice MakeChoice(
            _In_ std::function<std::wstring(std::wstring const&)> const& text,
            _In_ wchar_t const* word,
            _In_ wchar_t const* labelKey)
        {
            return settingskit::Choice{ Value(word), text(labelKey) };
        }

        // A switch for each command the requester may be let run, named as the palette names it.
        void AddPermissionSwitches(
            _Inout_ settingskit::Catalog& catalog,
            _In_ std::function<std::wstring(std::wstring const&)> const& text,
            _In_ automation::Requester who,
            _In_ wchar_t const* tab)
        {
            for (auto const id : automation::PermissionCommands())
            {
                std::wstring nameKey{ L"CommandNameInspectPatch" };
                std::wstring descriptionKey{ L"CommandDescriptionInspectPatch" };

                if (id != automation::InspectCommandId)
                {
                    auto const* spec = commands::FindCommandSpec(id);

                    if (spec == nullptr)
                    {
                        continue;
                    }

                    nameKey = spec->NameKey;
                    descriptionKey = spec->DescriptionKey;
                }

                settingskit::Setting setting{};
                setting.id = automation::PermissionSettingId(who, id);
                setting.tab = tab;
                setting.label = text(nameKey);
                setting.description = text(descriptionKey);
                setting.kind = Kind::Switch;
                setting.defaultValue = Value(automation::AllowedByDefault(who, id));
                catalog.AddSetting(std::move(setting));
            }
        }

        commandkit::ParamInfo TakesAnything(_In_ wchar_t const* name, _In_ commandkit::ParamKind exactKind)
        {
            commandkit::ParamInfo parameter{};
            parameter.name = name;
            parameter.kind = commandkit::ParamKind::Any;
            parameter.exactKind = exactKind;
            parameter.optional = true;
            return parameter;
        }
    }

    _Use_decl_annotations_
    std::wstring_view ThemeWord(int32_t theme) noexcept
    {
        return theme >= 0 && static_cast<size_t>(theme) < ThemeWords.size() ? ThemeWords[theme] : ThemeWords[0];
    }

    _Use_decl_annotations_
    std::optional<int32_t> ThemeFromWord(std::wstring_view word) noexcept
    {
        for (size_t i = 0; i < ThemeWords.size(); i++)
        {
            if (word == ThemeWords[i])
            {
                return static_cast<int32_t>(i);
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring_view BackdropWord(int32_t backdrop) noexcept
    {
        return backdrop >= 0 && static_cast<size_t>(backdrop) < BackdropWords.size() ? BackdropWords[backdrop] : BackdropWords[0];
    }

    _Use_decl_annotations_
    std::optional<int32_t> BackdropFromWord(std::wstring_view word) noexcept
    {
        for (size_t i = 0; i < BackdropWords.size(); i++)
        {
            if (word == BackdropWords[i])
            {
                return static_cast<int32_t>(i);
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring_view StepsViewWord(int32_t view) noexcept
    {
        return view >= 0 && static_cast<size_t>(view) < StepsViewWords.size() ? StepsViewWords[view] : StepsViewWords[1];
    }

    _Use_decl_annotations_
    std::optional<int32_t> StepsViewFromWord(std::wstring_view word) noexcept
    {
        for (size_t i = 0; i < StepsViewWords.size(); i++)
        {
            if (word == StepsViewWords[i])
            {
                return static_cast<int32_t>(i);
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring ColorText(uint32_t argb)
    {
        constexpr wchar_t Digits[]{ L"0123456789ABCDEF" };
        std::wstring result(9, L'#');

        for (size_t i = 8; i >= 1; --i)
        {
            result[i] = Digits[argb & 0xF];
            argb >>= 4;
        }

        return result;
    }

    _Use_decl_annotations_
    std::optional<uint32_t> ColorFromText(std::wstring_view text) noexcept
    {
        if (text.size() != 9 || text[0] != L'#')
        {
            return std::nullopt;
        }

        uint32_t argb{};

        for (size_t i = 1; i < text.size(); i++)
        {
            auto const c = text[i];
            uint32_t digit{};

            if (c >= L'0' && c <= L'9') { digit = c - L'0'; }
            else if (c >= L'A' && c <= L'F') { digit = c - L'A' + 10; }
            else if (c >= L'a' && c <= L'f') { digit = c - L'a' + 10; }
            else { return std::nullopt; }

            argb = (argb << 4) | digit;
        }

        return argb;
    }

    _Use_decl_annotations_
    void AddPatchbaySettings(
        settingskit::Catalog& catalog,
        std::function<std::wstring(std::wstring const&)> const& text)
    {
        for (auto const& area : Areas)
        {
            catalog.AddArea(settingskit::Area{ area.Id, text(area.TitleKey), L"", area.Glyph });
        }

        for (auto const& tab : Tabs)
        {
            catalog.AddTab(settingskit::Tab{ tab.Id, tab.Area, text(tab.TitleKey), L"", tab.Custom });
        }

        for (auto const& row : StartupSwitches)
        {
            AddSwitch(catalog, text, row);
        }

        for (auto const& row : EditingSwitches)
        {
            AddSwitch(catalog, text, row);
        }

        {
            settingskit::Setting theme{};
            theme.id = settingsids::Theme;
            theme.tab = settingsids::WindowTab;
            theme.label = text(L"AppearanceTheme");
            theme.description = text(L"SettingThemeHint");
            theme.kind = Kind::Choice;
            theme.choices = {
                MakeChoice(text, ThemeWords[0], L"AppearanceThemeSystem"),
                MakeChoice(text, ThemeWords[1], L"AppearanceThemeLight"),
                MakeChoice(text, ThemeWords[2], L"AppearanceThemeDark"),
            };
            theme.defaultValue = Value(ThemeWords[0]);
            catalog.AddSetting(std::move(theme));
        }

        {
            settingskit::Setting backdrop{};
            backdrop.id = settingsids::Backdrop;
            backdrop.tab = settingsids::WindowTab;
            backdrop.label = text(L"AppearanceBackdrop");
            backdrop.description = text(L"SettingBackdropHint");
            backdrop.kind = Kind::Choice;
            backdrop.choices = {
                MakeChoice(text, BackdropWords[0], L"AppearanceBackdropSolid"),
                MakeChoice(text, BackdropWords[1], L"AppearanceBackdropMica"),
                MakeChoice(text, BackdropWords[2], L"AppearanceBackdropAcrylic"),
            };
            backdrop.defaultValue = Value(BackdropWords[0]);
            catalog.AddSetting(std::move(backdrop));
        }

        AddSwitch(catalog, text, { settingsids::UseCustomColor, settingsids::WindowTab, L"AppearanceCustomColor", L"SettingCustomColorHint", false });

        {
            settingskit::Setting color{};
            color.id = settingsids::WindowColor;
            color.tab = settingsids::WindowTab;
            color.label = text(L"AppearanceColorPicker");
            color.description = text(L"SettingWindowColorHint");
            color.kind = Kind::Color;
            // midiapp::MidiAppSettings::DefaultBackgroundColorArgb
            color.defaultValue = Value(ColorText(0xFF202020));
            catalog.AddSetting(std::move(color));
        }

        AddSwitch(catalog, text, { settingsids::AlwaysOnTop, settingsids::WindowTab, L"SettingAlwaysOnTop", L"SettingAlwaysOnTopHint", false });

        {
            settingskit::Setting view{};
            view.id = settingsids::StepsView;
            view.tab = settingsids::WindowTab;
            view.label = text(L"SettingStepsView");
            view.description = text(L"SettingStepsViewHint");
            view.kind = Kind::Choice;
            view.choices = {
                MakeChoice(text, StepsViewWords[0], L"SettingStepsViewSmallIcons"),
                MakeChoice(text, StepsViewWords[1], L"SettingStepsViewLargeIcons"),
                MakeChoice(text, StepsViewWords[2], L"SettingStepsViewList"),
            };
            // AppSettings' default.
            view.defaultValue = Value(StepsViewWords[1]);
            catalog.AddSetting(std::move(view));
        }

        AddPermissionSwitches(catalog, text, automation::Requester::Script, settingsids::ScriptCommandsTab);
        AddPermissionSwitches(catalog, text, automation::Requester::Mcp, settingsids::McpCommandsTab);
    }

    _Use_decl_annotations_
    std::vector<std::wstring> RegisterSettingsCommands(
        commandkit::CommandRegistry& registry,
        settingskit::Catalog const& catalog,
        settingskit::Store& store,
        std::function<std::wstring(std::wstring const&)> const& text)
    {
        std::vector<std::wstring> failed{};

        // Both take their arguments as given and check them here, so "true" isn't taken for on
        // before the setting says what it takes.
        commandkit::CommandInfo set{};
        set.id = settingsids::SetCommand;
        set.lineName = L"SetSetting";
        set.name = text(L"CommandNameSetSetting");
        set.description = text(L"CommandDescriptionSetSetting");
        set.group = text(L"CommandGroupSettings");
        set.params = { TakesAnything(L"Path", commandkit::ParamKind::Text), TakesAnything(L"Value", commandkit::ParamKind::Any) };

        auto const* catalogPointer = &catalog;
        auto* storePointer = &store;

        if (!registry.Register(std::move(set),
            [catalogPointer, storePointer, text](commandkit::Context& context) -> commandkit::Task
            {
                if (!context.Given(L"Path") || !context.Given(L"Value") ||
                    context.Arg(L"Path").GetKind() != Value::Kind::Text)
                {
                    context.Fail(text(L"SettingsCommandNeedsPathAndValue"));
                }

                auto const* setting = catalogPointer->FindByPath(context.Arg(L"Path").AsText());

                if (setting == nullptr)
                {
                    context.Fail(text(L"SettingsCommandNoSuchSetting"));
                }

                std::wstring why{};
                auto const value = settingskit::Coerce(*setting, context.Arg(L"Value"), why);

                if (!why.empty())
                {
                    context.Fail(why);
                }

                storePointer->Set(setting->id, value);

                // A setting kept outside the app (start with Windows) can refuse the change.
                auto const now = storePointer->Get(setting->id);
                auto const applied = (now.GetKind() == Value::Kind::Text && value.GetKind() == Value::Kind::Text)
                    ? commandkit::SameName(now.AsText(), value.AsText())
                    : now == value;

                // The Settings window shows why under the switch.
                if (!applied)
                {
                    context.Fail(text(setting->id == settingsids::StartWithWindows ?
                        L"SettingsStartupNotApplied" : L"SettingsCommandNotApplied"));
                }

                co_return {};
            }))
        {
            failed.emplace_back(settingsids::SetCommand);
        }

        commandkit::CommandInfo reset{};
        reset.id = settingsids::ResetCommand;
        reset.lineName = L"ResetSetting";
        reset.name = text(L"CommandNameResetSetting");
        reset.description = text(L"CommandDescriptionResetSetting");
        reset.group = text(L"CommandGroupSettings");
        reset.params = { TakesAnything(L"Path", commandkit::ParamKind::Text), TakesAnything(L"Tab", commandkit::ParamKind::Text) };

        if (!registry.Register(std::move(reset),
            [catalogPointer, storePointer, text](commandkit::Context& context) -> commandkit::Task
            {
                auto const hasPath = context.Given(L"Path");
                auto const hasTab = context.Given(L"Tab");

                if (hasPath == hasTab)
                {
                    context.Fail(text(L"SettingsCommandNeedsPathOrTab"));
                }

                auto const argument = context.Arg(hasPath ? L"Path" : L"Tab");

                if (argument.GetKind() != Value::Kind::Text)
                {
                    context.Fail(text(L"SettingsCommandNeedsPathOrTab"));
                }

                if (hasPath)
                {
                    auto const* setting = catalogPointer->FindByPath(argument.AsText());

                    if (setting == nullptr)
                    {
                        context.Fail(text(L"SettingsCommandNoSuchSetting"));
                    }

                    storePointer->Reset(setting->id);
                }
                else
                {
                    auto const* tab = catalogPointer->FindTabByPath(argument.AsText());

                    if (tab == nullptr)
                    {
                        context.Fail(text(L"SettingsCommandNoSuchTab"));
                    }

                    for (auto const* setting : catalogPointer->SettingsOf(tab->id))
                    {
                        storePointer->Reset(setting->id);
                    }
                }

                co_return {};
            }))
        {
            failed.emplace_back(settingsids::ResetCommand);
        }

        return failed;
    }
}
