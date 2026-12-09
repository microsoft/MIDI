// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppSettingsCommandTests.h"
#include "AppSettingsCommand.h"
#include "AppDocument.h"
#include "FakeAppearanceSettings.h"
#include "SequencerSettingsCatalog.h"

#include <limits>

using namespace WEX::Common;
using namespace WEX::TestExecution;
using namespace midisequencer;
using commandkit::Value;

namespace
{
    struct SettingsCommands
    {
        AppDocument Document{};
        FakeAppearance Settings{};
        std::shared_ptr<AppearanceSettingsAdapter> Adapter{
            std::make_shared<AppearanceSettingsAdapter>(Document.Journal, Settings.Access()) };
        settingskit::Catalog Catalog{};
        settingskit::Store Store{ Catalog };
        std::vector<std::wstring> Notifications{};
        std::vector<CommandResult> Results{};
        size_t Calls{ 0 };
        commandkit::CommandRegistry Registry{};
        AppCommandBindings Bindings{ Registry, Callbacks() };

        SettingsCommands()
        {
            VERIFY_IS_TRUE(AddSequencerSettings(Catalog, [](std::wstring_view key) { return std::wstring{ key }; }));
            BindSequencerSettings(Store, [adapter = std::weak_ptr{ Adapter }]() { return adapter.lock(); });
            (void)Store.AddListener([this](std::wstring const& id) { Notifications.push_back(id); });
            VERIFY_IS_TRUE(Bindings.Register().IsDone());
        }

        ApplicationCommandHost Callbacks()
        {
            return {
                .ReadContext = []() { return CommandContext{}; },
                .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
                .Run = [this](ApplicationCommandRequest request, CommandCompletion complete)
                {
                    ++Calls;
                    complete(RunSettingsCommand(*Adapter, Store, request));
                },
                .Text = [](std::wstring_view key) { return std::wstring{ key }; },
                .Report = [this](std::wstring_view, CommandResult const& result) { Results.push_back(result); },
            };
        }

        CommandResult Run(_In_ std::wstring_view id, _In_ ApplicationCommandArguments arguments = {})
        {
            auto const invocation = Bindings.Invoke(id, commandkit::Source::Button, std::move(arguments));
            VERIFY_IS_TRUE(invocation->Result.has_value());
            return *invocation->Result;
        }
    };
}

void AppSettingsCommandTests::SettingsUseTypedArgumentsAndOneJournal()
{
    SettingsCommands commands{};
    commandkit::RunOptions options{};
    options.args = { { L"Path", Value(L"settings.theme") }, { L"Value", Value(L"dark") } };
    auto const run = commands.Registry.Start(L"settings.set", std::move(options));
    VERIFY_IS_TRUE(run->State() == commandkit::RunState::Done);
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, commands.Settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Notifications.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"settings.theme" }, commands.Notifications.back());
    VERIFY_IS_FALSE(commands.Document.Dirty);
    VERIFY_IS_FALSE(commands.Document.Undo.CanUndo());

    auto const undone = commands.Document.Journal.Undo(commands.Document.Song, commands.Adapter.get());
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_IS_FALSE(undone.ChangedSong());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, commands.Settings.Values.at(AppearanceSetting::Theme));

    // Applying the existing default keeps redo; malformed requests never reach the adapter.
    VERIFY_IS_TRUE(commands.Run(L"settings.reset", { .Path = L"settings.theme" }).IsDone());
    VERIFY_IS_TRUE(commands.Document.Journal.CanRedo());
    auto const calls = commands.Calls;
    VERIFY_IS_TRUE(commands.Run(L"settings.set", { .Path = L"settings.theme" }).Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(commands.Run(L"settings.reset", { .Path = L"settings.theme", .Tab = settingsids::StyleTab }).Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(calls, commands.Calls);
    VERIFY_IS_TRUE(commands.Document.Journal.CanRedo());
}

void AppSettingsCommandTests::ResetTabKeepsSharedMiddleC()
{
    SettingsCommands commands{};
    commands.Settings.Values.at(AppearanceSetting::MiddleCDefault) = L"5";
    commands.Settings.Values.at(AppearanceSetting::MiddleCOverride) = L"3";
    commands.Settings.Values.at(AppearanceSetting::NoteNames) = L"1";
    commands.Settings.Values.at(AppearanceSetting::NoteNamesCustomFlats) = L"0";
    VERIFY_IS_TRUE(commands.Run(L"settings.reset", { .Tab = settingsids::NoteNamesTab }).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"5" }, commands.Settings.Values.at(AppearanceSetting::MiddleCDefault));
    VERIFY_ARE_EQUAL(std::wstring{}, commands.Settings.Values.at(AppearanceSetting::MiddleCOverride));
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, commands.Settings.Values.at(AppearanceSetting::NoteNames));
    VERIFY_ARE_EQUAL(std::wstring{ L"26" }, commands.Settings.Values.at(AppearanceSetting::NoteNamesCustomFlats));
    VERIFY_ARE_EQUAL(size_t{ 3 }, commands.Document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 3 }, commands.Notifications.size());
    VERIFY_IS_FALSE(commands.Document.Dirty);

    auto const failed = commands.Run(L"settings.reset", { .Path = L"settings.middleCDefault" });
    VERIFY_IS_TRUE(failed.Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ CommandArgumentsMessageKey }, failed.MessageKey);
    VERIFY_ARE_EQUAL(std::wstring{ L"5" }, commands.Settings.Values.at(AppearanceSetting::MiddleCDefault));
    VERIFY_ARE_EQUAL(size_t{ 3 }, commands.Notifications.size());
    VERIFY_ARE_EQUAL(size_t{ 3 }, commands.Document.Journal.UndoEntryCount());
}

void AppSettingsCommandTests::SettingFailuresKeepTheirResult()
{
    SettingsCommands commands{};
    commands.Settings.IgnoreWrites = true;
    auto const failed = commands.Run(L"settings.set", { .Path = L"settings.theme", .Value = Value(L"dark") });
    VERIFY_IS_TRUE(failed.Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, failed.MessageKey);
    commands.Settings.IgnoreWrites = false;

    AppearanceEditToken token{};
    VERIFY_IS_TRUE(commands.Adapter->BeginColorEdit(token).IsDone());
    auto const busy = commands.Run(L"settings.set", { .Path = L"settings.theme", .Value = Value(L"dark") });
    VERIFY_IS_TRUE(busy.Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, busy.MessageKey);
    VERIFY_IS_TRUE(commands.Adapter->CancelColorEdit(token).IsDone());

    size_t reads{ 0 };
    commands.Settings.OnRead = [&]()
    {
        if (++reads == 2) { commands.Settings.Values.at(AppearanceSetting::Theme) = L"1"; }
    };
    auto const stale = commands.Run(L"settings.set", { .Path = L"settings.theme", .Value = Value(L"dark") });
    VERIFY_IS_TRUE(stale.Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(stale.WhyStale == StaleReason::SettingChanged);
    commands.Settings.OnRead = {};
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, commands.Settings.Values.at(AppearanceSetting::Theme));
    VERIFY_IS_TRUE(commands.Run(L"settings.set", {
        .Path = L"settings.noteNamesCustomFlats", .Value = Value(std::numeric_limits<double>::quiet_NaN()) }).Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(commands.Notifications.empty());
    VERIFY_ARE_EQUAL(size_t{ 0 }, commands.Document.Journal.UndoEntryCount());
    VERIFY_IS_FALSE(commands.Document.Dirty);
}

void AppSettingsCommandTests::TabResetReportsPartialFailure()
{
    SettingsCommands commands{};
    commands.Settings.Values.at(AppearanceSetting::NoteNames) = L"1";
    commands.Settings.Values.at(AppearanceSetting::NoteNamesCustomFlats) = L"0";
    commands.Settings.Values.at(AppearanceSetting::MiddleCOverride) = L"3";
    size_t reads{ 0 };
    (void)commands.Store.AddListener([&](std::wstring const& id)
    {
        if (id == L"settings.noteNames")
        {
            commands.Settings.OnRead = [&]()
            {
                if (++reads == 2) { commands.Settings.Values.at(AppearanceSetting::NoteNamesCustomFlats) = L"1"; }
            };
        }
    });

    auto const result = commands.Run(L"settings.reset", { .Tab = settingsids::NoteNamesTab });
    VERIFY_IS_TRUE(result.Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, result.MessageKey);
    VERIFY_IS_TRUE(result.Detail.find(L"SettingChanged") != std::wstring::npos);
    commands.Settings.OnRead = {};
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, commands.Settings.Values.at(AppearanceSetting::NoteNames));
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, commands.Settings.Values.at(AppearanceSetting::NoteNamesCustomFlats));
    VERIFY_ARE_EQUAL(std::wstring{ L"3" }, commands.Settings.Values.at(AppearanceSetting::MiddleCOverride));
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Notifications.size());
    VERIFY_IS_FALSE(commands.Document.Dirty);
}

void AppSettingsCommandTests::WindowAndHarmonyTogglesUseTheirOwnHistoryRules()
{
    SettingsCommands commands{};
    VERIFY_IS_TRUE(commands.Run(L"app.alwaysOnTop", { .On = true }).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, commands.Settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_IS_TRUE(commands.Run(L"settings.alwaysOnTop", { .On = false }).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, commands.Settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_ARE_EQUAL(size_t{ 0 }, commands.Document.Journal.UndoEntryCount());

    VERIFY_IS_TRUE(commands.Run(L"harmony.romanNumerals", { .On = false }).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, commands.Settings.Values.at(AppearanceSetting::ShowRomanNumerals));
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Document.Journal.UndoEntryCount());
    auto const undone = commands.Document.Journal.Undo(commands.Document.Song, commands.Adapter.get());
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_IS_FALSE(undone.ChangedSong());
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, commands.Settings.Values.at(AppearanceSetting::ShowRomanNumerals));
    VERIFY_IS_TRUE(commands.Run(L"app.alwaysOnTop").IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, commands.Settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_IS_TRUE(commands.Document.Journal.CanRedo());
    VERIFY_IS_FALSE(commands.Document.Dirty);
}
