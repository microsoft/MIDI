// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The choices Studio setup and Clock and sync keep, as steps Edit > Undo can take back
// (PageSettingsJournal.h). A change from the page, an Undo and a Redo all keep a choice the same
// way, so each one reaches the engine, the device connections, the status bar and the pages.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "PageSettingsJournal.h"
#include "SettingsStatePage.h"
#include "StringResources.h"
#include "StudioSetup.h"

#include <algorithm>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        std::wstring StepName(_In_z_ wchar_t const* key)
        {
            return std::wstring{ res::GetString(key) };
        }

        seq::StudioDevicesSetting SavedStudioDevices()
        {
            auto const& pc = seq::AppSettings::Current();
            seq::StudioDevicesSetting setting{};

            for (auto const& output : pc.ClockOutputs())
            {
                seq::DeviceSync sync{};
                sync.Clock = output.Clock;
                sync.StartStop = output.StartStop;
                sync.SongPosition = output.SongPosition;
                sync.Tempo = output.Tempo;
                sync.OffsetMilliseconds = output.OffsetMilliseconds;
                setting.Sync.push_back(seq::DeviceSyncSetting{ seq::EndpointRef{ output.EndpointName, output.EndpointId }, output.Group, sync });
            }

            for (auto const& port : pc.PortsOff())
            {
                setting.Ports.push_back(seq::PortSwitch{ seq::EndpointRef{ port.EndpointName, port.EndpointId }, port.Group, port.PlayTo, port.RecordFrom });
            }

            return setting;
        }
    }

    void MainWindow::InitializePageSettings()
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !m_appearanceSettings || m_pageSettings);

        auto journal = std::make_unique<seq::PageSettingsJournal>(m_document.Journal, m_appearanceSettings.get());
        auto const weak = get_weak();

        // A Clock and sync choice reaches the engine at once: following another device's clock
        // is part of what Play does, so the engine mustn't keep following after it's turned off.
        auto const clockChanged = [weak](bool offsets)
        {
            auto const window = weak.get();

            if (!window || window->m_closing)
            {
                return;
            }

            if (offsets)
            {
                window->m_directory->ApplyOffsets(seq::AppSettings::Current().ApplyDeviceOffsets());
            }

            auto applied = window->ApplyEngineSettings();

            if (!applied.IsDone())
            {
                window->ReportShellDialogResult(applied);
            }

            window->PrepareConnectionsAsync();
            window->UpdateProtocolNote();
            window->UpdateStatusBar();

            // Studio setup shows which device gets time code.
            window->CheckSettingsStatePages();
        };

        seq::PageSettingAccess follow{};
        follow.Name = StepName(L"ClockTempoFromHeading");
        follow.Read = []() { return seq::EncodeFollowClockSetting(seq::AppSettings::Current().FollowClock()); };
        follow.Write = [](std::wstring_view text)
        {
            auto const value = seq::DecodeFollowClockSetting(text);

            if (value)
            {
                seq::AppSettings::Current().FollowClock(*value);
            }

            return value.has_value();
        };
        follow.Refresh = [clockChanged]() { clockChanged(false); };
        journal->Add(seq::FollowClockSettingKey, std::move(follow));

        seq::PageSettingAccess timeCode{};
        timeCode.Name = StepName(L"TimeCodeHeading");
        timeCode.Read = []() { return seq::EncodeTimeCodeSetting(seq::AppSettings::Current().TimeCode()); };
        timeCode.Write = [](std::wstring_view text)
        {
            auto const value = seq::DecodeTimeCodeSetting(text);

            if (value)
            {
                seq::AppSettings::Current().TimeCode(*value);
            }

            return value.has_value();
        };
        timeCode.Refresh = [clockChanged]() { clockChanged(false); };
        journal->Add(seq::TimeCodeSettingKey, std::move(timeCode));

        seq::PageSettingAccess offsets{};
        offsets.Name = StepName(L"ApplyOffsetsCheck");
        offsets.Read = []() { return seq::EncodePageSettingFlag(seq::AppSettings::Current().ApplyDeviceOffsets()); };
        offsets.Write = [](std::wstring_view text)
        {
            auto const value = seq::DecodePageSettingFlag(text);

            if (value)
            {
                seq::AppSettings::Current().ApplyDeviceOffsets(*value);
            }

            return value.has_value();
        };
        offsets.Refresh = [clockChanged]() { clockChanged(true); };
        journal->Add(seq::ApplyDeviceOffsetsSettingKey, std::move(offsets));

        seq::PageSettingAccess songEnd{};
        songEnd.Name = StepName(L"StopAtSongEndCheck");
        songEnd.Read = []() { return seq::EncodePageSettingFlag(seq::AppSettings::Current().StopAtSongEnd()); };
        songEnd.Write = [](std::wstring_view text)
        {
            auto const value = seq::DecodePageSettingFlag(text);

            if (value)
            {
                seq::AppSettings::Current().StopAtSongEnd(*value);
            }

            return value.has_value();
        };
        songEnd.Refresh = [clockChanged]() { clockChanged(false); };
        journal->Add(seq::StopAtSongEndSettingKey, std::move(songEnd));

        seq::PageSettingAccess studio{};
        studio.Name = StepName(L"StudioDialogTitle");
        studio.Read = []() { return seq::EncodeStudioDevicesSetting(SavedStudioDevices()); };
        studio.Write = [weak](std::wstring_view text)
        {
            auto const value = seq::DecodeStudioDevicesSetting(text);

            if (!value)
            {
                return false;
            }

            std::vector<seq::ClockOutputSetting> outputs{};

            for (auto const& sync : value->Sync)
            {
                seq::ClockOutputSetting output{};
                output.EndpointId = sync.Endpoint.Id;
                output.EndpointName = sync.Endpoint.Name;
                output.Group = sync.Group;
                output.Clock = sync.Sync.Clock;
                output.StartStop = sync.Sync.StartStop;
                output.SongPosition = sync.Sync.SongPosition;
                output.Tempo = sync.Sync.Tempo;
                output.OffsetMilliseconds = sync.Sync.OffsetMilliseconds;
                outputs.push_back(std::move(output));
            }

            std::vector<seq::PortSetting> ports{};

            for (auto const& port : value->Ports)
            {
                ports.push_back(seq::PortSetting{ port.Endpoint.Id, port.Endpoint.Name, port.Group, port.PlayTo, port.RecordFrom });
            }

            // A group turned off while the music plays would keep the notes it's holding.
            // Stopping first ends them while the group can still hear it. Undo and Redo do the
            // same as the page.
            if (auto const window = weak.get(); window && !window->m_closing && window->m_engine != nullptr && window->m_engine->IsPlaying())
            {
                auto const before = window->SavedPortSwitches();
                seq::EndpointKey const key = [&window](seq::EndpointRef const& endpoint) { return window->EndpointKeyOf(endpoint); };
                auto const turningOff = std::any_of(value->Ports.begin(), value->Ports.end(), [&before, &key](seq::PortSwitch const& port)
                {
                    return !port.PlayTo && (seq::GroupsOff(before, port.Endpoint, true, key) & (1u << (port.Group & 0x0F))) == 0;
                });

                if (turningOff)
                {
                    window->Stop();
                }
            }

            auto& pc = seq::AppSettings::Current();
            pc.ClockOutputs(outputs);
            pc.PortsOff(ports);
            return true;
        };
        studio.Refresh = [weak]()
        {
            auto const window = weak.get();

            if (!window || window->m_closing)
            {
                return;
            }

            auto applied = window->ApplyEngineSettings();

            if (!applied.IsDone())
            {
                window->ReportShellDialogResult(applied);
            }

            // Reads the new devices in full, opens them, and updates the status bar. Clock and
            // sync shows the devices that get the clock.
            window->RefreshEndpoints();
            window->CheckSettingsStatePages();
        };
        journal->Add(seq::StudioDevicesSettingKey, std::move(studio));

        m_pageSettings = std::move(journal);
    }

    _Use_decl_annotations_
    bool MainWindow::ChangePageSetting(std::wstring_view key, std::wstring_view value) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const result = m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                m_pageSettings ? m_pageSettings->Change(key, value) : seq::CommandNotAvailable(seq::CommandShellMessageKey);

            // A new step, which also leaves nothing to redo.
            UpdateUndoButtons();

            if (result.IsDone())
            {
                return true;
            }

            MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"settings.page", result).c_str());

            if (!m_closing)
            {
                ShowMessage(res::GetString(result.MessageKey));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                if (!m_closing)
                {
                    ShowMessage(res::GetString(seq::UnexpectedFailureMessageKey));
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a Settings page change failure.")
        }

        return false;
    }

    void MainWindow::SettleSettingsStatePages() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            for (auto const& weak : { m_studioSettingsPage, m_clockSettingsPage, m_remoteSettingsPage })
            {
                if (auto const page = weak.lock())
                {
                    page->Settle();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep what the Settings pages drawn from the window's state were showing.")
    }

    bool MainWindow::SettingsStatePagesHaveUnkept() const noexcept
    {
        try
        {
            if (m_closing)
            {
                return false;
            }

            for (auto const& weak : { m_studioSettingsPage, m_clockSettingsPage, m_remoteSettingsPage })
            {
                if (auto const page = weak.lock(); page && page->HasUnkept())
                {
                    return true;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the Settings pages drawn from the window's state for changes waiting.")

        return false;
    }
}
