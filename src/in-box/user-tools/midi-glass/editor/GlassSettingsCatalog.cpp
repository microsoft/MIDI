// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GlassSettingsCatalog.h"

#include "GlassAutomation.h"
#include "GlassCommands.h"
#include "PaletteView.h"

#include <utility>

namespace midiglass::settings
{
    namespace
    {
        using ::midiapp::toolsettings::SwitchRow;

        std::vector<SwitchRow> PermissionSwitches(_In_ bool mcp)
        {
            auto const who = mcp ? assist::Requester::Mcp : assist::Requester::Script;
            std::vector<SwitchRow> rows{};

            // Named as the palette names each command.
            for (auto const id : assist::PermissionCommands())
            {
                std::wstring nameKey{ L"CommandNameInspectLayout" };
                std::wstring descriptionKey{ L"CommandDescriptionInspectLayout" };

                if (id != assist::InspectCommandId)
                {
                    auto const* spec = commands::FindCommandSpec(id);

                    if (spec == nullptr)
                    {
                        continue;
                    }

                    nameKey = spec->NameKey;
                    descriptionKey = spec->DescriptionKey;
                }

                rows.push_back({ assist::PermissionSettingId(who, id), L"", nameKey, descriptionKey,
                    assist::AllowedByDefault(who, id) });
            }

            return rows;
        }
    }

    _Use_decl_annotations_
    void AddGlassSettings(
        settingskit::Catalog& catalog,
        std::function<std::wstring(std::wstring const&)> const& text)
    {
        // The defaults match AppSettings, so a reset puts back what a new install has.
        ::midiapp::toolsettings::ToolCatalog tool{};
        tool.FirstTab = settingsids::RunningTab;
        tool.FirstTabTitleKey = L"SettingsTabRunning";
        tool.FirstTabSwitches = {
            { settingsids::KeepAwakeWhileRunning, settingsids::RunningTab, L"SettingKeepAwake", L"SettingKeepAwakeHint", false },
        };
        tool.PaneViewId = settingsids::AddPaneView;
        tool.PaneViewKey = L"SettingAddPaneView";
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
        return ::midiapp::toolsettings::RegisterSettingsCommands(registry, catalog, store, text, {});
    }
}
