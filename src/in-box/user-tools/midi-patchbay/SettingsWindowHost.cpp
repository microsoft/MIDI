// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Patchbay's part of the Settings window: its own rows, its commands and how keys reach them, and
// where each change goes. Each change reaches the library and the patch windows on a later turn,
// through App, so nothing restyles inside the control that made the change.

#include "pch.h"
#include "SettingsWindowHost.h"

#include "App.xaml.h"
#include "AppSettings.h"
#include "PatchbayAutomation.h"
#include "PatchbayCommands.h"
#include "PatchbayDocking.h"
#include "PatchbaySettingsCatalog.h"
#include "StringResources.h"
#include "resource.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;
namespace ids = ::midipatchbay::settingsids;

namespace midipatchbay
{
    namespace
    {
        using App = winrt::midipatchbay::implementation::App;

        // The same folder as the pane layouts, and the same file name Windows MIDI Sequencer uses.
        constexpr wchar_t ShortcutsFolder[] = L"Microsoft\\Windows MIDI Patchbay";
        constexpr wchar_t ShortcutsFileName[] = L"Keyboard shortcuts.json";

        constexpr wchar_t OnlineHelpUri[] = L"https://microsoft.github.io/MIDI/tools/midipatchbay/";

        // The window's layout folder, under the patch windows' Layouts folder, so neither replaces
        // the other's last arrangement.
        constexpr wchar_t LayoutFolder[] = L"Microsoft\\Windows MIDI Patchbay\\Layouts\\Settings";

        std::filesystem::path LocalAppData()
        {
            wil::unique_cotaskmem_string local{};
            THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));

            return std::filesystem::path{ local.get() };
        }

        void BindPatchbaySettings(_Inout_ settingskit::Store& store)
        {
            auto const bindSwitch = [&store](wchar_t const* id, std::function<bool()> get, std::function<void(bool)> set)
                {
                    store.Bind(id, settingskit::Binding{
                        [get = std::move(get)]() { return commandkit::Value(get()); },
                        [set = std::move(set)](commandkit::Value const& value) { set(value.AsBool()); } });
                };

            bindSwitch(ids::StartWithWindows,
                []() { return AppSettings::StartsWithWindows(); },
                // A refusal (a policy, say) leaves the old value, and settings.set says so.
                [](bool value) { (void)AppSettings::TrySetStartsWithWindows(value); });

            bindSwitch(ids::StartMinimized,
                []() { return AppSettings::Current().StartMinimized(); },
                [](bool value) { AppSettings::Current().StartMinimized(value); });

            bindSwitch(ids::ActivateSavedPatches,
                []() { return AppSettings::Current().ActivateSavedPatchesAtStartup(); },
                [](bool value) { AppSettings::Current().ActivateSavedPatchesAtStartup(value); });

            bindSwitch(ids::MinimizeToNotificationArea,
                []() { return AppSettings::Current().MinimizeToNotificationArea(); },
                [](bool value) { AppSettings::Current().MinimizeToNotificationArea(value); });

            bindSwitch(ids::WarnAboutLoops,
                []() { return AppSettings::Current().WarnAboutLoops(); },
                [](bool value) { AppSettings::Current().WarnAboutLoops(value); });

            bindSwitch(ids::ConfirmCanvasRemove,
                []() { return AppSettings::Current().ConfirmCanvasRemove(); },
                [](bool value) { AppSettings::Current().ConfirmCanvasRemove(value); });

            bindSwitch(ids::ShowAllFonts,
                []() { return AppSettings::Current().ShowAllFonts(); },
                [](bool value) { AppSettings::Current().ShowAllFonts(value); });

            bindSwitch(ids::ShowAssistant,
                []() { return AppSettings::Current().ShowAssistant(); },
                [](bool value) { AppSettings::Current().ShowAssistant(value); });

            store.Bind(ids::StepsView, settingskit::Binding{
                []() { return commandkit::Value(std::wstring{ settings::StepsViewWord(static_cast<int32_t>(AppSettings::Current().StepsPaneView())) }); },
                [](commandkit::Value const& value)
                {
                    if (auto const view = settings::StepsViewFromWord(value.AsText()))
                    {
                        AppSettings::Current().StepsPaneView(static_cast<StepsView>(*view));
                    }
                } });

            // Each check reads these again, so a change applies to the next step a script or MCP
            // client asks for.
            for (auto const who : { automation::Requester::Script, automation::Requester::Mcp })
            {
                for (auto const command : automation::PermissionCommands())
                {
                    std::wstring id{ command };
                    store.Bind(automation::PermissionSettingId(who, id), settingskit::Binding{
                        [who, id]() { return commandkit::Value(AppSettings::Current().CommandPermitted(who, id)); },
                        [who, id](commandkit::Value const& value)
                        {
                            try
                            {
                                AppSettings::Current().CommandPermitted(who, id, value.AsBool());
                            }
                            CATCH_LOG()
                        } });
                }
            }
        }

        ::midiapp::ToolSettingsWindowHooks MakeHooks()
        {
            ::midiapp::ToolSettingsWindowHooks hooks{};
            hooks.Text = [](std::wstring const& key) { return std::wstring{ resources::GetString(key) }; };
            hooks.Settings = []() -> ::midiapp::MidiAppSettings& { return AppSettings::Current(); };
            hooks.AddSettings = [](settingskit::Catalog& catalog, auto const& text) { settings::AddPatchbaySettings(catalog, text); };
            hooks.BindSettings = BindPatchbaySettings;
            hooks.RegisterSettingsCommands = settings::RegisterSettingsCommands;

            // Every command is here so its keys can be changed, but most only run in a patch window.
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
                                action.WhyNot = []() { return std::wstring{ resources::GetString(L"CommandWhyNotPatchWindowOnly") }; };
                            }

                            return action;
                        });
                };

            // Without the folder the window still opens; it just can't keep keys or its place.
            try
            {
                hooks.ShortcutsFile = ShortcutsFile();
                hooks.LayoutFolder = LocalAppData() / LayoutFolder;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to find where Settings keeps its files.")

            hooks.OnlineHelpUri = OnlineHelpUri;
            hooks.IconResourceId = IDI_APPICON;

            // The patch windows name notes and show values in their step summaries.
            hooks.RedrawValues = [](bool) { App::ApplyAppearanceToEditors(); };

            hooks.ApplySettingChange = [](std::wstring const& id) { App::ApplySettingChangeEverywhere(id); };
            hooks.ApplyShortcutOverrides = [](std::wstring const& json) { App::ApplyShortcutOverrides(json); };
            hooks.AlwaysOnTopFromPin = [](bool pinned) { App::AlwaysOnTopFromPin(pinned); };
            hooks.ActivateLibrary = []() { App::ActivateLibraryWindow(); };
            hooks.MakeMcpTab = [](settingskit::ui::SettingsPage& page) { return App::MakeMcpSettingsTab(page); };
            hooks.Release = [](::midiapp::ToolSettingsWindow const* host)
                {
                    App::ReleaseSettingsWindow(static_cast<SettingsWindowHost const*>(host));
                };

            hooks.RouteKey = [](docking::ShortcutKeyEvent const& event, bool textFocused, commandkit::CommandRegistry&)
                {
                    return RoutePatchbayKey(event, textFocused);
                };

            return hooks;
        }
    }

    std::filesystem::path ShortcutsFile()
    {
        return LocalAppData() / ShortcutsFolder / ShortcutsFileName;
    }

    SettingsWindowHost::SettingsWindowHost() :
        ToolSettingsWindow(MakeHooks())
    {
    }
}
