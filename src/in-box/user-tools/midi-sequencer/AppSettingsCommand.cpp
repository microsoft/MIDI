// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppSettingsCommand.h"
#include "SequencerSettingsCatalog.h"

#include <cmath>
#include <utility>
#include <vector>

namespace midisequencer
{
    namespace
    {
        bool OwnedSetting(_In_ settingskit::Setting const& setting) noexcept
        {
            auto const definition = FindAppearanceSetting(setting.id);
            return definition && HasSequencerSettingRow(definition->Setting) && !setting.permission;
        }

        CommandResult ApplyAndNotify(
            _Inout_ AppearanceSettingsAdapter& adapter,
            _Inout_ settingskit::Store& store,
            _In_ std::wstring const& id,
            _In_ commandkit::Value const& value)
        {
            auto result = ApplySequencerSetting(adapter, id, value);
            if (result.IsDone()) { store.NotifyChanged(id); }
            return result;
        }
    }

    _Use_decl_annotations_
    CommandResult RunSettingsCommand(
        AppearanceSettingsAdapter& adapter, settingskit::Store& store, ApplicationCommandRequest const& request)
    {
        if (adapter.ColorEditActive())
        {
            return CommandNotAvailable(GestureMessageKey);
        }

        auto const& arguments = request.Arguments;
        if (request.Operation == ApplicationCommand::SetAlwaysOnTop ||
            request.Operation == ApplicationCommand::SetRomanNumerals)
        {
            if (arguments.Path || arguments.Value || arguments.Tab)
            {
                return CommandFailed(CommandArgumentsMessageKey, L"This setting toggle accepts only on.");
            }
            auto const setting = request.Operation == ApplicationCommand::SetAlwaysOnTop ?
                AppearanceSetting::AlwaysOnTop : AppearanceSetting::ShowRomanNumerals;
            auto const key = request.Operation == ApplicationCommand::SetAlwaysOnTop ?
                L"settings.alwaysOnTop" : L"settings.showRomanNumerals";
            auto const on = arguments.On ? *arguments.On : adapter.Current(setting) != L"1";
            auto result = adapter.Change(key, on ? L"1" : L"0");
            if (result.IsDone()) { store.NotifyChanged(key); }
            return result;
        }

        auto const& catalog = store.GetCatalog();
        if (request.Operation == ApplicationCommand::SetSetting)
        {
            if (!arguments.Path || !arguments.Value || arguments.Tab || arguments.On)
            {
                return CommandFailed(CommandArgumentsMessageKey, L"Setting a value requires Path and Value only.");
            }
            auto const setting = catalog.FindByPath(*arguments.Path);
            if (!setting || !OwnedSetting(*setting))
            {
                return CommandFailed(CommandArgumentsMessageKey, L"The setting isn't owned by the Sequencer catalog.");
            }
            if (arguments.Value->GetKind() == commandkit::Value::Kind::Number && !std::isfinite(arguments.Value->AsNumber()))
            {
                return CommandFailed(CommandArgumentsMessageKey, L"A setting requires a finite number.");
            }
            std::wstring why{};
            auto const value = settingskit::Coerce(*setting, *arguments.Value, why);
            if (value.IsNothing())
            {
                return CommandFailed(CommandArgumentsMessageKey, std::move(why));
            }
            return ApplyAndNotify(adapter, store, setting->id, value);
        }

        if (request.Operation != ApplicationCommand::ResetSetting || arguments.Value || arguments.On ||
            arguments.Path.has_value() == arguments.Tab.has_value())
        {
            return CommandFailed(CommandArgumentsMessageKey, L"Resetting requires either a setting Path or a Tab.");
        }

        if (arguments.Path)
        {
            auto const setting = catalog.FindByPath(*arguments.Path);
            if (!setting || !OwnedSetting(*setting))
            {
                return CommandFailed(CommandArgumentsMessageKey, L"The setting isn't owned by the Sequencer catalog.");
            }
            return ApplyAndNotify(adapter, store, setting->id, setting->defaultValue);
        }

        auto const tab = catalog.FindTabByPath(*arguments.Tab);
        if (!tab)
        {
            return CommandFailed(CommandArgumentsMessageKey, L"The Settings tab wasn't found.");
        }
        std::vector<settingskit::Setting const*> resets{};
        for (auto const setting : catalog.SettingsOf(tab->id))
        {
            if (!OwnedSetting(*setting))
            {
                return CommandFailed(CommandArgumentsMessageKey, L"The tab contains a setting this operation can't reset.");
            }
            if (FindAppearanceSetting(setting->id)->Setting != AppearanceSetting::MiddleCDefault)
            {
                resets.push_back(setting);
            }
        }
        bool completedSetting{ false };
        for (auto const setting : resets)
        {
            auto result = ApplyAndNotify(adapter, store, setting->id, setting->defaultValue);
            if (!result.IsDone())
            {
                if (!completedSetting) { return result; }
                return CommandFailed(UnexpectedFailureMessageKey,
                    L"The tab reset stopped after earlier settings completed. " + DescribeForLog(setting->id, result));
            }
            completedSetting = true;
        }
        return CommandDone();
    }
}
