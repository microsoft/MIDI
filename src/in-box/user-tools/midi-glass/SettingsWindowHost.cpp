// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Glass's part of the Settings window: its own rows, its commands and how keys reach them, and
// where each change goes. Each change reaches the library and the layout editors on a later turn,
// through App, so nothing restyles inside the control that made the change.

#include "pch.h"
#include "SettingsWindowHost.h"

#include "App.xaml.h"
#include "AppSettings.h"
#include "GlassAutomation.h"
#include "GlassCommands.h"
#include "GlassDocking.h"
#include "GlassSettingsCatalog.h"
#include "PaletteView.h"
#include "StringResources.h"
#include "SyncDialogs.h"
#include "resource.h"

namespace resources = ::midiglass::resources;
namespace ids = ::midiglass::settingsids;

namespace midiglass
{
    namespace
    {
        using App = winrt::midiglass::implementation::App;

        // The same file name Windows MIDI Sequencer and Windows MIDI Patchbay use.
        constexpr wchar_t ShortcutsFileName[] = L"Keyboard shortcuts.json";

        constexpr wchar_t OnlineHelpUri[] = L"https://microsoft.github.io/MIDI/tools/midiglass/";

        // The window's layout folder, under the editors' Pane layouts folder, so neither replaces
        // the other's last arrangement.
        constexpr wchar_t PaneLayoutsFolder[] = L"Pane layouts";
        constexpr wchar_t LayoutFolder[] = L"Settings";

        void BindGlassSettings(_Inout_ settingskit::Store& store)
        {
            auto const bindSwitch = [&store](wchar_t const* id, std::function<bool()> get, std::function<void(bool)> set)
                {
                    store.Bind(id, settingskit::Binding{
                        [get = std::move(get)]() { return commandkit::Value(get()); },
                        [set = std::move(set)](commandkit::Value const& value) { set(value.AsBool()); } });
                };

            bindSwitch(ids::KeepAwakeWhileRunning,
                []() { return AppSettings::Current().KeepAwakeWhileRunning(); },
                [](bool value) { AppSettings::Current().KeepAwakeWhileRunning(value); });

            bindSwitch(ids::ShowAllFonts,
                []() { return AppSettings::Current().ShowAllFonts(); },
                [](bool value) { AppSettings::Current().ShowAllFonts(value); });

            store.Bind(ids::AddPaneView, settingskit::Binding{
                []() { return commandkit::Value(std::wstring{ ::midiapp::palette::ViewWord(AppSettings::Current().AddPaneView()) }); },
                [](commandkit::Value const& value)
                {
                    if (auto const view = ::midiapp::palette::ViewFromWord(value.AsText()))
                    {
                        AppSettings::Current().AddPaneView(*view);
                    }
                } });

            bindSwitch(ids::ShowAssistant,
                []() { return AppSettings::Current().ShowAssistant(); },
                [](bool value) { AppSettings::Current().ShowAssistant(value); });

            // Each check reads these again, so a change applies to the next step a script or MCP
            // client asks for.
            for (auto const who : { assist::Requester::Script, assist::Requester::Mcp })
            {
                for (auto const command : assist::PermissionCommands())
                {
                    std::wstring id{ command };
                    store.Bind(assist::PermissionSettingId(who, id), settingskit::Binding{
                        [who, id]() { return commandkit::Value(AppSettings::Current().CommandPermitted(who, id)); },
                        [who, id](commandkit::Value const& value)
                        {
                            try
                            {
                                AppSettings::Current().CommandPermitted(who, id, value.AsBool());
                            }
                            CATCH_LOG();
                        } });
                }
            }
        }

        ::midiapp::ToolSettingsWindowHooks MakeHooks()
        {
            ::midiapp::ToolSettingsWindowHooks hooks{};
            hooks.Text = [](std::wstring const& key) { return std::wstring{ resources::GetString(key) }; };
            hooks.Settings = []() -> ::midiapp::MidiAppSettings& { return AppSettings::Current(); };
            hooks.AddSettings = [](settingskit::Catalog& catalog, auto const& text) { settings::AddGlassSettings(catalog, text); };
            hooks.BindSettings = BindGlassSettings;
            hooks.RegisterSettingsCommands = settings::RegisterSettingsCommands;

            // Every command is here so its keys can be changed, but most only run in a layout editor.
            hooks.RegisterCommands = [](commandkit::CommandRegistry& registry, auto const& text, auto const& runFor)
                {
                    return commands::RegisterCommands(registry, text,
                        [runFor](commands::CommandSpec const& spec)
                        {
                            commands::CommandAction action{};

                            if (auto run = runFor(spec.Id))
                            {
                                action.Run = std::move(run);
                            }
                            else
                            {
                                action.WhyNot = []() { return std::wstring{ resources::GetString(L"CommandWhyNotEditorOnly") }; };
                            }

                            return action;
                        });
                };

            hooks.ShortcutsFile = ShortcutsFile();

            if (auto const folder = ::midiglass::devicesync::DataFile(PaneLayoutsFolder); !folder.empty())
            {
                hooks.LayoutFolder = std::filesystem::path{ folder } / LayoutFolder;
            }

            hooks.OnlineHelpUri = OnlineHelpUri;
            hooks.IconResourceId = IDI_APPICON;

            // The layout editors name notes and show values on their controls.
            hooks.RedrawValues = [](bool middleC)
                {
                    if (middleC)
                    {
                        App::ApplyNoteNamesToAllWindows();
                    }
                    else
                    {
                        App::ApplyValueDisplayToAllWindows();
                    }
                };

            hooks.ApplySettingChange = [](std::wstring const& id) { App::ApplySettingChangeEverywhere(id); };
            hooks.ApplyShortcutOverrides = [](std::wstring const& json) { App::ApplyShortcutOverrides(json); };
            hooks.AlwaysOnTopFromPin = [](bool pinned) { App::AlwaysOnTopFromPin(pinned); };
            hooks.ActivateLibrary = []() { App::ActivateLibraryWindow(); };
            hooks.MakeMcpTab = [](settingskit::ui::SettingsPage& page) { return App::MakeMcpSettingsTab(page); };
            hooks.Release = [](::midiapp::ToolSettingsWindow const* host)
                {
                    App::ReleaseSettingsWindow(static_cast<SettingsWindowHost const*>(host));
                };

            hooks.RouteKey = [](docking::ShortcutKeyEvent const& event, bool textFocused, commandkit::CommandRegistry& registry)
                {
                    switch (::midiglass::RouteGlassKey(event, textFocused))
                    {
                    case ::midiglass::GlassKeyRoute::Commands:
                        return docking::ShortcutRoute::Registry;

                    case ::midiglass::GlassKeyRoute::CommandsWithoutPane:
                    {
                        auto const result = registry.HandleKey(commandkit::KeyChord{ event.key, event.modifiers }, {});

                        return result != commandkit::KeyResult::NotHandled
                            ? docking::ShortcutRoute::Handled
                            : docking::ShortcutRoute::FocusedControl;
                    }

                    default:
                        return docking::ShortcutRoute::FocusedControl;
                    }
                };

            return hooks;
        }
    }

    std::filesystem::path ShortcutsFile()
    {
        auto const path = ::midiglass::devicesync::DataFile(ShortcutsFileName);
        return path.empty() ? std::filesystem::path{} : std::filesystem::path{ path };
    }

    SettingsWindowHost::SettingsWindowHost() :
        ToolSettingsWindow(MakeHooks())
    {
    }
}
