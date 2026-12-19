// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window's description of the former gear popup's settings: their areas, tabs and
// rows. Each SettingsModel id is the setting's journal key, and every change goes through
// AppearanceSettingsAdapter::Change, so the Settings window, the old controls, commands and
// undo all share one path. Always on top also has a row under Appearance > Window.

#pragma once

#include "AppearanceSettings.h"
#include "AppCommand.h"

#include "SettingsCatalog.h"
#include "SettingsStore.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace midisequencer
{
    namespace settingsids
    {
        // The Settings pages from the migration contract, in its order. Playback and performance
        // has no settings yet, so it's added between MIDI and studio and Assistance once it has.
        // Performance recording settings are files the sequencer saves, so they're under Files
        // and saving, as the migration ledger has them. Remote control has a place of its own,
        // after MIDI and studio, so it's easy to find.
        inline constexpr wchar_t AppearanceArea[]{ L"appearance" };
        inline constexpr wchar_t EditingArea[]{ L"editing" };
        inline constexpr wchar_t FilesArea[]{ L"files" };
        inline constexpr wchar_t MidiArea[]{ L"midi" };
        inline constexpr wchar_t RemoteArea[]{ L"remote" };
        inline constexpr wchar_t AssistanceArea[]{ L"assistance" };

        inline constexpr wchar_t StyleTab[]{ L"appearance.style" };
        inline constexpr wchar_t WindowTab[]{ L"appearance.window" };
        inline constexpr wchar_t TimelineTab[]{ L"editing.timeline" };
        inline constexpr wchar_t NoteNamesTab[]{ L"editing.noteNames" };
        inline constexpr wchar_t KeyAndChordsTab[]{ L"editing.keyAndChords" };
        inline constexpr wchar_t SavingTab[]{ L"files.saving" };
        inline constexpr wchar_t PerformanceTab[]{ L"files.performanceRecording" };
        inline constexpr wchar_t DefaultOutputTab[]{ L"midi.defaultOutput" };
        inline constexpr wchar_t StudioSetupTab[]{ L"midi.studioSetup" };
        inline constexpr wchar_t ClockTab[]{ L"midi.clock" };
        inline constexpr wchar_t RemoteControlTab[]{ L"remote.control" };
        inline constexpr wchar_t AssistantTab[]{ L"assistance.assistant" };
        inline constexpr wchar_t McpTab[]{ L"assistance.mcp" };
        inline constexpr wchar_t McpPage[]{ L"app.mcpPermissions" };

        // Tab::custom values. The app draws these tabs itself; with no drawing, the window lists
        // the tab's settings.
        inline constexpr wchar_t StylePage[]{ L"sequencer.appearance" };
        inline constexpr wchar_t NoteNamesPage[]{ L"sequencer.noteNames" };
        inline constexpr wchar_t DefaultOutputPage[]{ L"sequencer.defaultOutput" };
        inline constexpr wchar_t PerformancePage[]{ L"sequencer.performance" };

        // The main window draws these from its own state: the devices, the sequence, and the PC's
        // studio, clock and remote control choices. They have no rows in the catalog.
        inline constexpr wchar_t StudioSetupPage[]{ L"sequencer.studioSetup" };
        inline constexpr wchar_t ClockPage[]{ L"sequencer.clock" };
        inline constexpr wchar_t RemoteControlPage[]{ L"sequencer.remoteControl" };
    }

    // The tab a command opens Settings at: Studio setup, Clock and sync, Performance recording and
    // Remote control are Settings pages. nullptr for every other command.
    wchar_t const* SettingsTabForCommand(_In_ ApplicationCommand operation) noexcept;

    // Whether the setting has a row in this catalog.
    bool HasSequencerSettingRow(_In_ AppearanceSetting setting) noexcept;
    settingskit::Kind SequencerSettingKind(_In_ AppearanceSetting setting) noexcept;

    // Adds the areas, tabs and settings. Areas already in the catalog are reused. Returns false,
    // having added nothing, if localize gives no text for a title, name or choice, or if a tab or
    // setting id is already there. Descriptions may be missing.
    bool AddSequencerSettings(
        _Inout_ settingskit::Catalog& catalog,
        _In_ std::function<std::wstring(std::wstring_view)> const& localize);

    // Between journal values and SettingsModel values. Switches are Bool, numbers Int, colors
    // "#AARRGGBB" text, and choices their ModelValue text. The middle C default reads as Nothing
    // while no valid shared default is stored. An unknown but well-formed style id passes through,
    // as it does in the adapter. nullopt: the value doesn't fit the setting.
    std::optional<commandkit::Value> ToSequencerModelValue(
        _In_ AppearanceSettingDefinition const& definition,
        _In_ std::wstring_view value);
    std::optional<std::wstring> FromSequencerModelValue(
        _In_ AppearanceSettingDefinition const& definition,
        _In_ commandkit::Value const& value);

    // What settings.set and settings.reset run for these ids, after Coerce. Converts the value and
    // calls adapter.Change, so the result, the journal entry and the refresh are Change's. A value
    // that doesn't fit, or Nothing for the middle C default (the panel never removes the shared
    // default), fails with the invalid-value message.
    CommandResult ApplySequencerSetting(
        _Inout_ AppearanceSettingsAdapter& adapter,
        _In_ std::wstring_view id,
        _In_ commandkit::Value const& value);

    // Binds each row to the adapter that adapter() returns, so the store reads the settings
    // themselves and never keeps a copy. get reads through AppearanceSettingsAdapter::Current.
    // set runs ApplySequencerSetting and throws unless it's Done; commands should call
    // ApplySequencerSetting instead, then Store::NotifyChanged, so they can report the result.
    // Each get and set calls adapter() once and holds what it returns until it finishes, so the
    // window can drop its own reference while a refresh is running. What adapter() returns must
    // also keep alive the journal and the settings access the adapter uses, because Change
    // records the journal entry after the refresh: an aliasing shared_ptr whose owner holds the
    // window as well as the adapter, say. adapter() should hold only weak references itself, and
    // must return the live adapter whenever the store can be read; a null one throws.
    void BindSequencerSettings(
        _Inout_ settingskit::Store& store,
        _In_ std::function<std::shared_ptr<AppearanceSettingsAdapter>()> adapter);
}
