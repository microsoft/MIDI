// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The choices Studio setup and Clock and sync keep. They aren't Settings rows, so they come to
// Edit > Undo this way instead: each change made on those pages is one step, and Undo and Redo
// set the choice back the way the page sets it, with the same side effects. Free of pch.h and
// XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ClockSync.h"
#include "EditJournal.h"
#include "StudioSetup.h"

namespace midisequencer
{
    // Ids for the journal only. They're not Settings rows, so settings.set doesn't know them.
    inline constexpr wchar_t FollowClockSettingKey[] = L"clock.followClock";
    inline constexpr wchar_t TimeCodeSettingKey[] = L"clock.timeCode";
    inline constexpr wchar_t ApplyDeviceOffsetsSettingKey[] = L"clock.applyDeviceOffsets";
    inline constexpr wchar_t StopAtSongEndSettingKey[] = L"clock.stopAtSongEnd";
    inline constexpr wchar_t StudioDevicesSettingKey[] = L"studio.devices";

    struct PageSettingAccess
    {
        // What Edit > Undo calls it, already localized.
        std::wstring Name{};

        // The choice as text, as the encoders below write it.
        std::function<std::wstring()> Read{};

        // Keeps the choice. Returns false, having changed nothing, for text it can't read.
        std::function<bool(std::wstring_view)> Write{};

        // Brings everything that uses the choice up to date: the engine, the device connections,
        // the status bar and the pages.
        std::function<void()> Refresh{};
    };

    // UI thread only. The journal and the next target outlive this.
    class PageSettingsJournal final : public SettingsJournalTarget
    {
    public:
        // Anything that isn't a page's choice goes to next, when there is one.
        PageSettingsJournal(_Inout_ EditJournal& journal, _In_opt_ SettingsJournalTarget* next);
        PageSettingsJournal(PageSettingsJournal const&) = delete;
        PageSettingsJournal& operator=(PageSettingsJournal const&) = delete;

        void Add(_In_ std::wstring_view key, _In_ PageSettingAccess access);

        // Keeps a page's choice, and records one step when it changed what's kept.
        CommandResult Change(_In_ std::wstring_view key, _In_ std::wstring_view value);

        SettingApplyResult ApplyIfUnchanged(_In_ std::wstring_view key,
            _In_ std::wstring_view expected, _In_ std::wstring_view value) override;

    private:
        struct Setting
        {
            std::wstring Key{};
            PageSettingAccess Access{};
        };

        Setting const* Find(_In_ std::wstring_view key) const noexcept;

        // Writes value, then brings everything up to date. When record is set, records the
        // change from expected to what's kept now; otherwise checks it's what was asked for. A
        // failure puts expected back.
        SettingApplyResult Apply(_In_ Setting const& setting, _In_ std::wstring const& expected,
            _In_ std::wstring_view value, _In_ bool record);

        EditJournal& m_journal;
        SettingsJournalTarget* m_next{ nullptr };
        std::vector<Setting> m_settings{};
        bool m_applying{ false };
    };

    // Fields as one text: each is its length, a colon, then the field itself, so any text fits.
    std::wstring EncodePageSettingFields(_In_ std::vector<std::wstring> const& fields);
    std::optional<std::vector<std::wstring>> DecodePageSettingFields(_In_ std::wstring_view value);

    std::wstring EncodePageSettingFlag(_In_ bool value);
    std::optional<bool> DecodePageSettingFlag(_In_ std::wstring_view value) noexcept;

    std::wstring EncodeFollowClockSetting(_In_ FollowClockSetting const& setting);
    std::optional<FollowClockSetting> DecodeFollowClockSetting(_In_ std::wstring_view value);

    std::wstring EncodeTimeCodeSetting(_In_ TimeCodeSetting const& setting);
    std::optional<TimeCodeSetting> DecodeTimeCodeSetting(_In_ std::wstring_view value);

    // What Studio setup keeps: what each device and group gets besides its notes, and the
    // groups it leaves alone.
    struct StudioDevicesSetting
    {
        std::vector<DeviceSyncSetting> Sync{};
        std::vector<PortSwitch> Ports{};
    };

    std::wstring EncodeStudioDevicesSetting(_In_ StudioDevicesSetting const& setting);
    std::optional<StudioDevicesSetting> DecodeStudioDevicesSetting(_In_ std::wstring_view value);
}
