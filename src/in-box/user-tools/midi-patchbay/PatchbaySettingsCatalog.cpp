// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbaySettingsCatalog.h"

#include "PatchbayAutomation.h"
#include "PatchbayCommands.h"
#include "PaletteView.h"

#include <utility>

namespace midipatchbay::settings
{
    namespace
    {
        using ::midiapp::toolsettings::SwitchRow;

        std::vector<SwitchRow> PermissionSwitches(_In_ bool mcp)
        {
            auto const who = mcp ? automation::Requester::Mcp : automation::Requester::Script;
            std::vector<SwitchRow> rows{};

            // Named as the palette names each command.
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

                rows.push_back({ automation::PermissionSettingId(who, id), L"", nameKey, descriptionKey,
                    automation::AllowedByDefault(who, id) });
            }

            return rows;
        }
    }

    _Use_decl_annotations_
    std::wstring_view StepsViewWord(int32_t view) noexcept
    {
        return ::midiapp::palette::ViewWord(static_cast<::midiapp::palette::PaletteView>(view));
    }

    _Use_decl_annotations_
    std::optional<int32_t> StepsViewFromWord(std::wstring_view word) noexcept
    {
        if (auto const view = ::midiapp::palette::ViewFromWord(word))
        {
            return static_cast<int32_t>(*view);
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void AddPatchbaySettings(
        settingskit::Catalog& catalog,
        std::function<std::wstring(std::wstring const&)> const& text)
    {
        // The defaults match AppSettings, so a reset puts back what a new install has.
        ::midiapp::toolsettings::ToolCatalog tool{};
        tool.FirstTab = settingsids::StartupTab;
        tool.FirstTabTitleKey = L"SettingsTabStartup";
        tool.FirstTabSwitches = {
            { settingsids::StartWithWindows, settingsids::StartupTab, L"SettingStartWithWindows", L"SettingStartWithWindowsHint", false },
            { settingsids::StartMinimized, settingsids::StartupTab, L"SettingStartMinimized", L"SettingStartMinimizedHint", false },
            { settingsids::ActivateSavedPatches, settingsids::StartupTab, L"SettingActivateAtStartup", L"SettingActivateAtStartupHint", true },
            { settingsids::MinimizeToNotificationArea, settingsids::StartupTab, L"SettingNotificationArea", L"SettingNotificationAreaHint", false },
        };
        tool.EditingSwitches = {
            { settingsids::WarnAboutLoops, settingsids::EditingTab, L"SettingWarnAboutLoops", L"SettingWarnAboutLoopsHint", true },
            { settingsids::ConfirmCanvasRemove, settingsids::EditingTab, L"SettingConfirmCanvasRemove", L"SettingConfirmCanvasRemoveHint", true },
        };
        tool.PaneViewId = settingsids::StepsView;
        tool.PaneViewKey = L"SettingStepsView";
        tool.PermissionSwitches = PermissionSwitches;

        ::midiapp::toolsettings::AddToolSettings(catalog, text, tool);
    }

    _Use_decl_annotations_
    std::vector<std::wstring> RegisterSettingsCommands(
        commandkit::CommandRegistry& registry,
        settingskit::Catalog const& catalog,
        settingskit::Store& store,
        std::function<std::wstring(std::wstring const&)> const& text)
    {
        return ::midiapp::toolsettings::RegisterSettingsCommands(registry, catalog, store, text,
            [](std::wstring const& id)
            {
                return std::wstring{ id == settingsids::StartWithWindows ? L"SettingsStartupNotApplied" : L"" };
            });
    }
}
