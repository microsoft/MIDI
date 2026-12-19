// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerSettingsCatalogTests.h"
#include "SequencerSettingsCatalog.h"
#include "AppCommandBindings.h"
#include "FakeAppearanceSettings.h"

#include <initializer_list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace WEX::TestExecution;
using namespace midisequencer;
using commandkit::Value;

namespace
{
    std::wstring EchoKey(std::wstring_view key)
    {
        return std::wstring{ key };
    }

    AppearanceSettingDefinition const& Definition(AppearanceSetting setting)
    {
        for (auto const& definition : AppearanceSettingsCatalog())
        {
            if (definition.Setting == setting)
            {
                return definition;
            }
        }
        throw std::logic_error("Every setting is in the catalog.");
    }

    size_t SettingCount(settingskit::Catalog const& catalog)
    {
        return catalog.All().size();
    }
}

void SequencerSettingsCatalogTests::AddsEveryGearAndWindowRow()
{
    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));

    // The contract's pages, in its order, for the ones that have settings.
    std::vector<std::wstring> areaIds{};
    for (auto const& area : catalog.Areas())
    {
        VERIFY_IS_FALSE(area.title.empty());
        VERIFY_IS_FALSE(area.glyph.empty());
        areaIds.push_back(area.id);
    }
    VERIFY_IS_TRUE(areaIds == (std::vector<std::wstring>{
        settingsids::AppearanceArea, settingsids::EditingArea, settingsids::FilesArea, settingsids::MidiArea, settingsids::RemoteArea,
        settingsids::AssistanceArea }));

    for (auto const& [id, area, custom] : std::initializer_list<std::tuple<wchar_t const*, wchar_t const*, wchar_t const*>>{
        { settingsids::StyleTab, settingsids::AppearanceArea, settingsids::StylePage },
        { settingsids::WindowTab, settingsids::AppearanceArea, L"" },
        { settingsids::TimelineTab, settingsids::EditingArea, L"" },
        { settingsids::NoteNamesTab, settingsids::EditingArea, settingsids::NoteNamesPage },
        { settingsids::KeyAndChordsTab, settingsids::EditingArea, L"" },
        { settingsids::SavingTab, settingsids::FilesArea, L"" },
        { settingsids::PerformanceTab, settingsids::FilesArea, settingsids::PerformancePage },
        { settingsids::DefaultOutputTab, settingsids::MidiArea, settingsids::DefaultOutputPage },
        { settingsids::StudioSetupTab, settingsids::MidiArea, settingsids::StudioSetupPage },
        { settingsids::ClockTab, settingsids::MidiArea, settingsids::ClockPage },
        { settingsids::RemoteControlTab, settingsids::RemoteArea, settingsids::RemoteControlPage },
        { settingsids::AssistantTab, settingsids::AssistanceArea, L"" },
        { settingsids::McpTab, settingsids::AssistanceArea, settingsids::McpPage },
    })
    {
        auto const tab = catalog.FindTab(id);
        VERIFY_IS_NOT_NULL(tab);
        VERIFY_ARE_EQUAL(std::wstring{ area }, tab->area);
        VERIFY_ARE_EQUAL(std::wstring{ custom }, tab->custom);
    }

    size_t rows{ 0 };
    for (auto const& definition : AppearanceSettingsCatalog())
    {
        auto const setting = catalog.Find(definition.Key);
        VERIFY_IS_TRUE(HasSequencerSettingRow(definition.Setting));
        VERIFY_IS_NOT_NULL(setting);
        ++rows;
        VERIFY_ARE_EQUAL(std::wstring{ definition.NameResourceKey }, setting->label);
        VERIFY_IS_TRUE(setting->kind == SequencerSettingKind(definition.Setting));
        VERIFY_ARE_EQUAL(definition.Choices.size(), setting->choices.size());
        for (size_t index = 0; index < setting->choices.size(); ++index)
        {
            VERIFY_IS_TRUE(setting->choices[index].value == Value(definition.Choices[index].ModelValue));
            VERIFY_ARE_EQUAL(std::wstring{ definition.Choices[index].NameResourceKey }, setting->choices[index].label);
        }
    }
    VERIFY_ARE_EQUAL(AppearanceSettingsCatalog().size(), rows);
    VERIFY_ARE_EQUAL(rows, SettingCount(catalog));
    for (auto const setting : catalog.All())
    {
        VERIFY_IS_TRUE(setting->tab != settingsids::McpTab);
    }

    // Defaults match AppSettings' and middle C's own.
    VERIFY_IS_TRUE(catalog.Find(L"settings.style")->defaultValue == Value(L"night-drive"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.theme")->defaultValue == Value(L"system"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.windowBackdrop")->defaultValue == Value(L"solid"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.useCustomBackgroundColor")->defaultValue == Value(false));
    VERIFY_IS_TRUE(catalog.Find(L"settings.backgroundColorArgb")->defaultValue == Value(L"#FF202020"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.alwaysOnTop")->defaultValue == Value(false));
    VERIFY_ARE_EQUAL(std::wstring{ L"AlwaysOnTopHelp" }, catalog.Find(L"settings.alwaysOnTop")->description);
    VERIFY_IS_TRUE(catalog.Find(L"settings.timelineScrollBar")->defaultValue == Value(L"overview"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.timelineScrollBarPlace")->defaultValue == Value(L"bottom"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.noteNames")->defaultValue == Value(L"followKey"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.middleCOverride")->defaultValue == Value(L"default"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.middleCDefault")->defaultValue.IsNothing());
    VERIFY_IS_TRUE(catalog.Find(L"settings.showRomanNumerals")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.chordTheoryTerms")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.playChordsOnHover")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.keyAndChordsInNewSequences")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.defaultOutput")->defaultValue == Value(L"0:"));
    VERIFY_IS_TRUE(catalog.Find(L"settings.showAssistant")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.autoSave")->defaultValue == Value(true));
    VERIFY_IS_TRUE(catalog.Find(L"settings.performanceFolder")->defaultValue == Value(L""));
    VERIFY_IS_TRUE(catalog.Find(L"settings.performanceFormat")->defaultValue == Value(L"standardMidiFile"));

    auto const flats = catalog.Find(L"settings.noteNamesCustomFlats");
    VERIFY_IS_TRUE(flats->defaultValue == Value(int64_t{ 26 }));
    VERIFY_ARE_EQUAL(0.0, flats->min);
    VERIFY_ARE_EQUAL(31.0, flats->max);
    VERIFY_ARE_EQUAL(1.0, flats->step);
    VERIFY_ARE_EQUAL(std::wstring{ L"MiddleCHeader" }, catalog.Find(L"settings.middleCOverride")->group);
    VERIFY_ARE_EQUAL(std::wstring{ L"MiddleCHeader" }, catalog.Find(L"settings.middleCDefault")->group);
    for (auto const& [key, tab] : std::initializer_list<std::pair<wchar_t const*, wchar_t const*>>{
        { L"settings.style", settingsids::StyleTab },
        { L"settings.alwaysOnTop", settingsids::WindowTab },
        { L"settings.timelineScrollBarPlace", settingsids::TimelineTab },
        { L"settings.middleCDefault", settingsids::NoteNamesTab },
        { L"settings.showRomanNumerals", settingsids::KeyAndChordsTab },
        { L"settings.chordTheoryTerms", settingsids::KeyAndChordsTab },
        { L"settings.playChordsOnHover", settingsids::KeyAndChordsTab },
        { L"settings.keyAndChordsInNewSequences", settingsids::KeyAndChordsTab },
        { L"settings.autoSave", settingsids::SavingTab },
        { L"settings.defaultOutput", settingsids::DefaultOutputTab },
        { L"settings.performanceFolder", settingsids::PerformanceTab },
        { L"settings.performanceFormat", settingsids::PerformanceTab },
        { L"settings.showAssistant", settingsids::AssistantTab } })
    {
        VERIFY_ARE_EQUAL(std::wstring{ tab }, catalog.Find(key)->tab);
    }
}

void SequencerSettingsCatalogTests::MissingTextOrDuplicatesAddNothing()
{
    for (auto const missing : { L"SettingsAreaMidi", L"SettingsTabSaving", L"SettingsTabWindow", L"AlwaysOnTopName", L"AutoSaveHeader", L"MiddleCHeader", L"NoteNamesCustom",
        L"StudioDialogTitle", L"ClockDialogTitle", L"PerformanceSettingsTitle", L"PerformanceFolderTitle", L"PerformanceFormatClip",
        L"SettingsTabMcp", L"SettingsAreaRemote", L"RemoteDialogTitle" })
    {
        settingskit::Catalog catalog{};
        auto const localize = [missing](std::wstring_view key)
        {
            return key == missing ? std::wstring{} : std::wstring{ key };
        };
        VERIFY_IS_FALSE(AddSequencerSettings(catalog, localize));
        VERIFY_ARE_EQUAL(size_t{ 0 }, catalog.Areas().size());
        VERIFY_ARE_EQUAL(size_t{ 0 }, SettingCount(catalog));
    }

    // A missing description is allowed.
    {
        settingskit::Catalog catalog{};
        auto const localize = [](std::wstring_view key)
        {
            return key == L"AutoSaveHelp" ? std::wstring{} : std::wstring{ key };
        };
        VERIFY_IS_TRUE(AddSequencerSettings(catalog, localize));
        VERIFY_IS_TRUE(catalog.Find(L"settings.autoSave")->description.empty());
    }

    // An area another part of the app added is reused; a second add finds its own tabs and stops.
    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(catalog.AddArea({ settingsids::AppearanceArea, L"Existing", L"", L"" }));
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));
    VERIFY_ARE_EQUAL(std::wstring{ L"Existing" }, catalog.FindArea(settingsids::AppearanceArea)->title);
    VERIFY_ARE_EQUAL(size_t{ 6 }, catalog.Areas().size());
    auto const settings = SettingCount(catalog);
    VERIFY_IS_FALSE(AddSequencerSettings(catalog, EchoKey));
    VERIFY_ARE_EQUAL(size_t{ 6 }, catalog.Areas().size());
    VERIFY_ARE_EQUAL(settings, SettingCount(catalog));

    settingskit::Catalog empty{};
    VERIFY_IS_FALSE(AddSequencerSettings(empty, {}));
    VERIFY_ARE_EQUAL(size_t{ 0 }, empty.Areas().size());
}

void SequencerSettingsCatalogTests::StudioSetupAndClockOpenAsSettingsPages()
{
    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));

    // Their menu items and keys open Settings at their pages. Studio setup, Clock and sync, and
    // Remote control are the app's own, with no rows, so nothing else can claim them. Performance
    // recording, once a dialog box, draws its own page for its two rows. Remote control was a dialog
    // box too.
    struct Page
    {
        ApplicationCommand Operation;
        wchar_t const* Id;
        wchar_t const* Area;
        wchar_t const* Custom;
        wchar_t const* Title;
        std::vector<std::wstring> Rows;
    };
    for (auto const& page : std::initializer_list<Page>{
        { ApplicationCommand::ShowStudioSetup, settingsids::StudioSetupTab, settingsids::MidiArea, settingsids::StudioSetupPage, L"StudioDialogTitle", {} },
        { ApplicationCommand::ShowClock, settingsids::ClockTab, settingsids::MidiArea, settingsids::ClockPage, L"ClockDialogTitle", {} },
        { ApplicationCommand::ShowPerformanceSettings, settingsids::PerformanceTab, settingsids::FilesArea, settingsids::PerformancePage,
            L"PerformanceSettingsTitle", { L"settings.performanceFolder", L"settings.performanceFormat" } },
        { ApplicationCommand::ShowRemoteControl, settingsids::RemoteControlTab, settingsids::RemoteArea, settingsids::RemoteControlPage, L"RemoteDialogTitle", {} } })
    {
        VERIFY_IS_TRUE(ShellHandlerFor(page.Operation) == ShellCommandHandler::SettingsTab);
        VERIFY_IS_NOT_NULL(SettingsTabForCommand(page.Operation));
        VERIFY_ARE_EQUAL(std::wstring{ page.Id }, std::wstring{ SettingsTabForCommand(page.Operation) });

        auto const tab = catalog.FindTab(page.Id);
        VERIFY_IS_NOT_NULL(tab);
        VERIFY_ARE_EQUAL(std::wstring{ page.Area }, tab->area);
        VERIFY_ARE_EQUAL(std::wstring{ page.Custom }, tab->custom);
        VERIFY_ARE_EQUAL(std::wstring{ page.Title }, tab->title);
        std::vector<std::wstring> rows{};
        for (auto const& setting : catalog.SettingsOf(page.Id))
        {
            rows.push_back(setting->id);
        }
        VERIFY_IS_TRUE(rows == page.Rows);
    }

    // Every other command has no page, and only these go to one.
    for (auto const& info : MappedCommands())
    {
        auto const page = SettingsTabForCommand(info.Operation) != nullptr;
        VERIFY_ARE_EQUAL(page, ShellHandlerFor(info.Operation) == ShellCommandHandler::SettingsTab);
        VERIFY_ARE_EQUAL(page, info.Operation == ApplicationCommand::ShowStudioSetup || info.Operation == ApplicationCommand::ShowClock ||
            info.Operation == ApplicationCommand::ShowPerformanceSettings || info.Operation == ApplicationCommand::ShowRemoteControl);
    }
}

void SequencerSettingsCatalogTests::ModelValuesRoundTripAndRejectMisfits()
{
    auto const roundTrip = [](AppearanceSetting setting, std::wstring_view journal, Value const& model)
    {
        auto const& definition = Definition(setting);
        auto const converted = ToSequencerModelValue(definition, journal);
        VERIFY_IS_TRUE(converted.has_value());
        VERIFY_IS_TRUE(*converted == model);
        auto const back = FromSequencerModelValue(definition, model);
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_ARE_EQUAL(std::wstring{ journal }, *back);
    };
    roundTrip(AppearanceSetting::Style, L"vellum", Value(L"vellum"));
    roundTrip(AppearanceSetting::Style, L"removed-style", Value(L"removed-style"));
    roundTrip(AppearanceSetting::Theme, L"2", Value(L"dark"));
    roundTrip(AppearanceSetting::Backdrop, L"1", Value(L"mica"));
    roundTrip(AppearanceSetting::UseCustomBackgroundColor, L"1", Value(true));
    roundTrip(AppearanceSetting::BackgroundColorArgb, L"0", Value(L"#00000000"));
    roundTrip(AppearanceSetting::BackgroundColorArgb, L"4294967295", Value(L"#FFFFFFFF"));
    roundTrip(AppearanceSetting::BackgroundColorArgb, L"305419896", Value(L"#12345678"));
    roundTrip(AppearanceSetting::TimelineScrollBar, L"1", Value(L"standard"));
    roundTrip(AppearanceSetting::TimelineScrollBarPlace, L"1", Value(L"top"));
    roundTrip(AppearanceSetting::AutoSave, L"0", Value(false));
    roundTrip(AppearanceSetting::NoteNames, L"3", Value(L"custom"));
    roundTrip(AppearanceSetting::NoteNamesCustomFlats, L"31", Value(int64_t{ 31 }));
    roundTrip(AppearanceSetting::MiddleCOverride, L"", Value(L"default"));
    roundTrip(AppearanceSetting::MiddleCOverride, L"5", Value(L"c5"));
    roundTrip(AppearanceSetting::MiddleCDefault, L"3", Value(L"c3"));
    roundTrip(AppearanceSetting::DefaultOutput, L"4:id:1Synth  ", Value(L"4:id:1Synth  "));
    roundTrip(AppearanceSetting::ShowAssistant, L"1", Value(true));
    roundTrip(AppearanceSetting::AlwaysOnTop, L"0", Value(false));
    roundTrip(AppearanceSetting::AlwaysOnTop, L"1", Value(true));
    roundTrip(AppearanceSetting::PerformanceFolder, L"", Value(L""));
    roundTrip(AppearanceSetting::PerformanceFolder, L"D:\\Music\\Takes", Value(L"D:\\Music\\Takes"));
    roundTrip(AppearanceSetting::PerformanceFormat, L"0", Value(L"standardMidiFile"));
    roundTrip(AppearanceSetting::PerformanceFormat, L"1", Value(L"clipFile"));

    auto const& color = Definition(AppearanceSetting::BackgroundColorArgb);
    VERIFY_ARE_EQUAL(std::wstring{ L"4280295456" }, FromSequencerModelValue(color, Value(L"#ff202020")).value());
    for (auto const bad : { L"#FF20202", L"FF202020", L"#FF20202G", L"#FF2020200", L"" })
    {
        VERIFY_IS_FALSE(FromSequencerModelValue(color, Value(bad)).has_value());
    }
    VERIFY_IS_FALSE(FromSequencerModelValue(color, Value(int64_t{ 7 })).has_value());

    // No shared middle C default reads as Nothing, which can't be written back.
    auto const& middleC = Definition(AppearanceSetting::MiddleCDefault);
    VERIFY_IS_TRUE(ToSequencerModelValue(middleC, L"").value().IsNothing());
    VERIFY_IS_FALSE(FromSequencerModelValue(middleC, Value{}).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(middleC, Value(L"default")).has_value());

    auto const& flats = Definition(AppearanceSetting::NoteNamesCustomFlats);
    VERIFY_ARE_EQUAL(std::wstring{ L"26" }, FromSequencerModelValue(flats, Value(26.0)).value());
    VERIFY_IS_FALSE(FromSequencerModelValue(flats, Value(26.5)).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(flats, Value(int64_t{ 32 })).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(flats, Value(int64_t{ -1 })).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(flats, Value(L"26")).has_value());

    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::AutoSave), Value(int64_t{ 1 })).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::AlwaysOnTop), Value(L"true")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::Theme), Value(L"Dark")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::Theme), Value(int64_t{ 2 })).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::Style), Value(L"Bad Style")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::DefaultOutput), Value(L"2:a")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::PerformanceFolder), Value(L"Takes")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::PerformanceFolder), Value(L"C:\\a|b")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::PerformanceFormat), Value(L"mid")).has_value());
    VERIFY_IS_FALSE(FromSequencerModelValue(Definition(AppearanceSetting::PerformanceFormat), Value(int64_t{ 1 })).has_value());

    // Stored values a row can't show are reported, not guessed at.
    VERIFY_IS_FALSE(ToSequencerModelValue(Definition(AppearanceSetting::Theme), L"3").has_value());
    VERIFY_IS_FALSE(ToSequencerModelValue(Definition(AppearanceSetting::NoteNames), L"").has_value());
}

void SequencerSettingsCatalogTests::ApplyRunsTheAdapterChange()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    auto const done = ApplySequencerSetting(adapter, L"settings.noteNames", Value(L"custom"));
    VERIFY_IS_TRUE(done.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"NoteNamesHeader" }, done.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"3" }, settings.Values.at(AppearanceSetting::NoteNames));
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::NoteNames));

    VERIFY_IS_TRUE(ApplySequencerSetting(adapter, L"settings.autoSave", Value(false)).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::AutoSave));
    VERIFY_IS_TRUE(ApplySequencerSetting(adapter, L"settings.alwaysOnTop", Value(true)).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_IS_TRUE(journal.CanRedo());

    auto const writes = settings.Writes;
    for (auto const& [id, value] : std::initializer_list<std::pair<wchar_t const*, Value>>{
        { L"settings.windowPlacement", Value(true) },
        { L"settings.noteNames", Value(L"bogus") },
        { L"settings.theme", Value(int64_t{ 2 }) },
        { L"settings.middleCDefault", Value{} } })
    {
        auto const failed = ApplySequencerSetting(adapter, id, value);
        VERIFY_IS_TRUE(failed.Status == CommandStatus::Failed);
        VERIFY_ARE_EQUAL(std::wstring{ CommandArgumentsMessageKey }, failed.MessageKey);
    }
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_IS_TRUE(journal.CanRedo());

    AppearanceEditToken token{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
    VERIFY_IS_TRUE(ApplySequencerSetting(adapter, L"settings.theme", Value(L"dark")).Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(adapter.CancelColorEdit(token).IsDone());
}

void SequencerSettingsCatalogTests::StoreReadsAndWritesThroughTheAdapter()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    auto adapter = std::make_shared<AppearanceSettingsAdapter>(journal, settings.Access());

    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));
    settingskit::Store store{ catalog };
    BindSequencerSettings(store, [&adapter]() { return adapter; });

    VERIFY_IS_TRUE(store.Get(L"settings.theme") == Value(L"system"));
    VERIFY_IS_TRUE(store.IsDefault(L"settings.theme"));
    VERIFY_IS_TRUE(store.Get(L"settings.middleCDefault").IsNothing());
    VERIFY_IS_TRUE(store.IsDefault(L"settings.middleCDefault"));

    size_t changes{ 0 };
    (void)store.AddListener([&changes](std::wstring const&) { ++changes; });
    store.Set(L"settings.theme", Value(L"dark"));
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 1 }, changes);
    VERIFY_IS_FALSE(store.IsDefault(L"settings.theme"));

    // The store keeps no copy: a change made elsewhere reads straight through.
    settings.Values.at(AppearanceSetting::Theme) = L"1";
    VERIFY_IS_TRUE(store.Get(L"settings.theme") == Value(L"light"));
    store.Reset(L"settings.theme");
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 2 }, journal.UndoEntryCount());

    // A value the setting can't take throws from set, so the store tells no listener.
    VERIFY_THROWS(store.Set(L"settings.noteNamesCustomFlats", Value(int64_t{ 40 })), std::runtime_error);
    VERIFY_ARE_EQUAL(std::wstring{ L"26" }, settings.Values.at(AppearanceSetting::NoteNamesCustomFlats));
    VERIFY_ARE_EQUAL(size_t{ 2 }, changes);

    settings.Values.at(AppearanceSetting::MiddleCDefault) = L"4";
    VERIFY_IS_TRUE(store.Get(L"settings.middleCDefault") == Value(L"c4"));
    VERIFY_THROWS(store.Reset(L"settings.middleCDefault"), std::runtime_error);
    VERIFY_ARE_EQUAL(std::wstring{ L"4" }, settings.Values.at(AppearanceSetting::MiddleCDefault));

    settings.Values.at(AppearanceSetting::NoteNames) = L"9";
    VERIFY_THROWS(store.Get(L"settings.noteNames"), std::runtime_error);

    adapter.reset();
    VERIFY_THROWS(store.Get(L"settings.theme"), std::logic_error);
    VERIFY_THROWS(BindSequencerSettings(store, {}), std::invalid_argument);
}

void SequencerSettingsCatalogTests::WindowRowUsesSharedGateWithoutHistory()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    UndoStack otherUndo{};
    EditJournal otherJournal{ otherUndo };
    FakeAppearance settings{};
    auto adapter = std::make_shared<AppearanceSettingsAdapter>(journal, settings.Access());
    AppearanceSettingsAdapter otherAdapter{ otherJournal, settings.Access() };

    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));
    settingskit::Store store{ catalog };
    BindSequencerSettings(store, [&adapter]() { return adapter; });

    // Window preferences don't consume the redo left by a reversible setting.
    VERIFY_IS_TRUE(adapter->Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, adapter.get()).Result.IsDone());
    VERIFY_IS_FALSE(Definition(AppearanceSetting::AlwaysOnTop).Journaled);
    VERIFY_IS_TRUE(store.Get(L"settings.alwaysOnTop") == Value(false));
    VERIFY_IS_TRUE(store.IsDefault(L"settings.alwaysOnTop"));

    size_t changes{ 0 };
    (void)store.AddListener([&changes](std::wstring const& id)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"settings.alwaysOnTop" }, id);
        ++changes;
    });

    auto const refreshes = settings.Refreshes;
    store.Set(L"settings.alwaysOnTop", Value(true));
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_IS_TRUE(settings.LastRefreshed == AppearanceSetting::AlwaysOnTop);
    VERIFY_ARE_EQUAL(refreshes + 1, settings.Refreshes);
    VERIFY_IS_FALSE(store.IsDefault(L"settings.alwaysOnTop"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, changes);
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.UndoEntryCount());
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_IS_TRUE(adapter->ApplyIfUnchanged(L"settings.alwaysOnTop", L"1", L"0") == SettingApplyResult::Gone);

    // An edit in another window blocks both commands and the Settings store.
    AppearanceEditToken token{};
    VERIFY_IS_TRUE(otherAdapter.BeginColorEdit(token).IsDone());
    auto const writes = settings.Writes;
    auto const blocked = ApplySequencerSetting(*adapter, L"settings.alwaysOnTop", Value(false));
    VERIFY_IS_TRUE(blocked.Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, blocked.MessageKey);
    VERIFY_THROWS(store.Reset(L"settings.alwaysOnTop"), std::runtime_error);
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 1 }, changes);
    VERIFY_IS_TRUE(otherAdapter.CancelColorEdit(token).IsDone());

    store.Reset(L"settings.alwaysOnTop");
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_ARE_EQUAL(size_t{ 2 }, changes);
    auto const resetWrites = settings.Writes;
    store.Reset(L"settings.alwaysOnTop");
    VERIFY_THROWS(store.Set(L"settings.alwaysOnTop", Value(L"true")), std::runtime_error);
    VERIFY_ARE_EQUAL(resetWrites, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 2 }, changes);

    // Failure restores the old preference and does not report a successful change.
    settings.FailRefresh = true;
    VERIFY_THROWS(store.Set(L"settings.alwaysOnTop", Value(true)), std::runtime_error);
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_ARE_EQUAL(size_t{ 2 }, changes);
    VERIFY_IS_FALSE(adapter->ColorEditActive());

    settings.Values.at(AppearanceSetting::AlwaysOnTop) = L"1";
    VERIFY_IS_TRUE(store.Get(L"settings.alwaysOnTop") == Value(true));
    store.Reset(L"settings.alwaysOnTop");
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::AlwaysOnTop));
    VERIFY_ARE_EQUAL(size_t{ 3 }, changes);
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.UndoEntryCount());
    VERIFY_IS_TRUE(journal.CanRedo());
}

void SequencerSettingsCatalogTests::SetKeepsTheAdapterThroughAReentrantClose()
{
    // Stands in for the window: it owns the journal, the settings access and the adapter.
    struct FakeWindow
    {
        UndoStack Undo{};
        EditJournal Journal{ Undo };
        FakeAppearance Settings{};
        std::shared_ptr<AppearanceSettingsAdapter> Adapter{};
        std::optional<size_t>* EntriesAtClose{ nullptr };

        ~FakeWindow()
        {
            if (EntriesAtClose != nullptr)
            {
                *EntriesAtClose = Journal.UndoEntryCount();
            }
        }
    };

    // The lease the window's provider hands out: the adapter, with the window behind it.
    struct Lease
    {
        std::shared_ptr<FakeWindow> Window;
        std::shared_ptr<AppearanceSettingsAdapter> Adapter;
    };

    std::optional<size_t> entriesAtClose{};
    auto window = std::make_shared<FakeWindow>();
    window->EntriesAtClose = &entriesAtClose;
    window->Adapter = std::make_shared<AppearanceSettingsAdapter>(window->Journal, window->Settings.Access());
    std::weak_ptr<FakeWindow> const watch{ window };
    std::weak_ptr<AppearanceSettingsAdapter> const watchAdapter{ window->Adapter };

    settingskit::Catalog catalog{};
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, EchoKey));
    settingskit::Store store{ catalog };
    BindSequencerSettings(store, [watch]() -> std::shared_ptr<AppearanceSettingsAdapter>
    {
        auto const strong = watch.lock();
        if (!strong || !strong->Adapter)
        {
            return nullptr;
        }
        auto lease = std::make_shared<Lease>(Lease{ strong, strong->Adapter });
        auto const target = lease->Adapter.get();
        return { std::move(lease), target };
    });

    // The refresh closes the window: it drops the adapter and the last outside reference to it.
    window->Settings.OnRefresh = [&window]()
    {
        window->Adapter.reset();
        window.reset();
    };

    bool aliveAfterSet{ false };
    (void)store.AddListener([&aliveAfterSet, &watch](std::wstring const&) { aliveAfterSet = !watch.expired(); });
    store.Set(L"settings.theme", Value(L"dark"));

    // Change finished on the leased adapter and recorded its entry before the window went.
    VERIFY_IS_TRUE(window == nullptr);
    VERIFY_IS_TRUE(watchAdapter.expired());
    VERIFY_IS_TRUE(watch.expired());
    VERIFY_IS_FALSE(aliveAfterSet);
    VERIFY_IS_TRUE(entriesAtClose.has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, entriesAtClose.value_or(0));

    // Nothing is kept between calls, so the closed window's settings can't be read.
    VERIFY_THROWS(store.Get(L"settings.theme"), std::logic_error);
}

void SequencerSettingsCatalogTests::SearchFindsBackgroundByItsKeywords()
{
    settingskit::Catalog catalog{};
    auto const localize = [](std::wstring_view key)
    {
        return key == L"AppearanceBackdropKeywords" ? std::wstring{ L" backdrop ;; Translucent;" } : std::wstring{ key };
    };
    VERIFY_IS_TRUE(AddSequencerSettings(catalog, localize));

    auto const backdrop = catalog.Find(L"settings.windowBackdrop");
    VERIFY_IS_TRUE(backdrop->keywords == (std::vector<std::wstring>{ L"backdrop", L"Translucent" }));

    auto const results = catalog.Search(L"TRANSLUCENT");
    VERIFY_ARE_EQUAL(size_t{ 1 }, results.size());
    VERIFY_IS_TRUE(results[0].setting == backdrop);
    VERIFY_IS_TRUE(results[0].match == settingskit::SearchResult::Match::Keyword);

    // A missing keyword resource adds no keywords and still adds the row.
    settingskit::Catalog bare{};
    VERIFY_IS_TRUE(AddSequencerSettings(bare, [](std::wstring_view key)
    {
        return key == L"AppearanceBackdropKeywords" ? std::wstring{} : std::wstring{ key };
    }));
    VERIFY_IS_TRUE(bare.Find(L"settings.windowBackdrop")->keywords.empty());
    VERIFY_IS_TRUE(bare.Search(L"translucent").empty());
}
