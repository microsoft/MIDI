// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Studio setup, Clock and sync, and Remote control are Settings pages. The main window draws them
// from its own state: the devices that are here, what the sequence uses, and the PC's choices.
// Each page is drawn again when any of that changes while it's open, and not for its own changes.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "MiddleC.h"
#include "SettingsStatePage.h"
#include "SettingsView.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Parts are kept apart, so two different lists never read the same.
        constexpr wchar_t PartEnd{ L'\x1F' };

        void Add(_Inout_ std::wstring& shows, _In_ std::wstring_view part)
        {
            shows.append(part);
            shows.push_back(PartEnd);
        }

        void Add(_Inout_ std::wstring& shows, _In_ int64_t number)
        {
            Add(shows, std::to_wstring(number));
        }

        void Add(_Inout_ std::wstring& shows, _In_ seq::EndpointRef const& endpoint)
        {
            Add(shows, endpoint.Id);
            Add(shows, endpoint.Name);
        }

        void Add(_Inout_ std::wstring& shows, _In_ seq::Color const& color)
        {
            Add(shows, static_cast<int64_t>((static_cast<uint32_t>(color.A) << 24) | (static_cast<uint32_t>(color.R) << 16) |
                (static_cast<uint32_t>(color.G) << 8) | color.B));
        }

        template<size_t Count>
        void AddFlags(_Inout_ std::wstring& shows, _In_ std::array<bool, Count> const& flags)
        {
            std::wstring text(Count, L'0');

            for (size_t index = 0; index < Count; ++index)
            {
                text[index] = flags[index] ? L'1' : L'0';
            }

            Add(shows, text);
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::OpenShellSettingsTab(wchar_t const* tab) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            auto const settings = m_settingsWindow;
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !settings || tab == nullptr || *tab == L'\0')
            {
                return seq::CommandNotAvailable(L"ShellHostUnavailable");
            }

            ShellTransitionOperation operation{ *this };
            settings->Open(tab, {}, {});
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || settings != m_settingsWindow)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            return settings->IsOpen() && manager->FocusedPane() == settings->PaneFor(tab) ?
                seq::CommandDone() : seq::CommandNotAvailable(L"ShellHostUnavailable");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a Settings page.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"A Settings page could not be opened.");
    }

    _Use_decl_annotations_
    std::shared_ptr<settingskit::ui::CustomTab> MainWindow::MakeSettingsStatePage(settingskit::ui::SettingsPage& page)
    {
        enum class Kind { Studio, Clock, Remote };

        auto const& custom = page.GetTab().custom;
        Kind kind{};

        if (custom == seq::settingsids::StudioSetupPage)
        {
            kind = Kind::Studio;
        }
        else if (custom == seq::settingsids::ClockPage)
        {
            kind = Kind::Clock;
        }
        else if (custom == seq::settingsids::RemoteControlPage)
        {
            kind = Kind::Remote;
        }
        else
        {
            return nullptr;
        }

        auto const weak = get_weak();
        seq::SettingsStatePageHost host{};

        host.Build = [weak, kind](controls::StackPanel const& panel, std::shared_ptr<void> const& draft, std::function<void()> saved)
            -> std::shared_ptr<seq::SettingsStateContent>
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);

            switch (kind)
            {
            case Kind::Studio:
                return window->BuildStudioSettingsPage(panel, std::move(saved));
            case Kind::Clock:
                return window->BuildClockSettingsPage(panel, draft, std::move(saved));
            default:
                return window->BuildRemoteSettingsPage(panel, std::move(saved));
            }
        };

        host.Shows = [weak, kind]() -> std::wstring
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);

            switch (kind)
            {
            case Kind::Studio:
                return window->StudioSettingsShows();
            case Kind::Clock:
                return window->ClockSettingsShows();
            default:
                return window->RemoteSettingsShows();
            }
        };

        auto made = std::make_shared<seq::SettingsStatePage>(page, std::move(host));
        (kind == Kind::Studio ? m_studioSettingsPage : kind == Kind::Clock ? m_clockSettingsPage : m_remoteSettingsPage) = made;
        return made;
    }

    void MainWindow::CheckSettingsStatePages() noexcept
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
                    page->CheckLater();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the Settings pages drawn from the window's state.")
    }

    std::wstring MainWindow::StudioSettingsShows()
    {
        std::wstring shows{};

        // The colors the page draws with.
        Add(shows, static_cast<int64_t>(RootGrid().ActualTheme()));
        Add(shows, m_palette.Text2);
        Add(shows, m_palette.Text3);

        // A note's name, for the transpose source's no-transpose key.
        Add(shows, static_cast<int64_t>(midiapp::middlec::NoteOctave(60)));

        Add(shows, L"trackScripts");
        Add(shows, static_cast<int64_t>(m_document.Id()));
        seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                Add(shows, track.Id);
                Add(shows, track.Name);
                Add(shows, !track.Script ? 0 : !track.Script->Enabled ? 1 : !track.Script->Bytes ? 2 : 3);
            }
            return true;
        });

        for (auto const& row : StudioRowsNow())
        {
            Add(shows, row.Endpoint);
            Add(shows, row.Group);

            for (auto const& name : row.Tracks)
            {
                Add(shows, name);
            }

            Add(shows, L"recording");

            for (auto const& name : row.RecordingTracks)
            {
                Add(shows, name);
            }

            Add(shows, std::format(L"{}{}{}{}{}{}{}{}{}{}{} {}", row.Metronome, row.TimeCode, row.SetsTempo, row.Transpose, row.OnlySaved,
                row.Sync.Clock, row.Sync.StartStop, row.Sync.SongPosition, row.Sync.Tempo, row.PlayToOff, row.RecordFromOff,
                row.Sync.OffsetMilliseconds));
        }

        Add(shows, L"transpose");
        auto const transpose = TransposeSourceInUse();
        Add(shows, transpose.Endpoint);
        Add(shows, std::format(L"{} {} {} {}", transpose.Group, transpose.Channel, static_cast<int32_t>(transpose.KeysDo), transpose.Playing.NoTransposeKey));

        // The devices: what the rows say about them, and every other one.
        Add(shows, L"devices");
        Add(shows, m_directory->SynthEndpointId());

        for (auto const& summary : m_directory->Snapshot())
        {
            auto const& live = summary.Live;
            Add(shows, live.EndpointDeviceId);
            Add(shows, live.Name);
            Add(shows, live.Description);
            Add(shows, live.ImagePath);
            AddFlags(shows, live.SourceGroups);
            AddFlags(shows, live.DestinationGroups);
            AddFlags(shows, summary.GroupSpeaksMidi2);

            for (size_t group = 0; group < live.SourceGroupNames.size(); ++group)
            {
                Add(shows, live.SourceGroupNames[group]);
                Add(shows, live.DestinationGroupNames[group]);
            }
        }

        return shows;
    }

    std::wstring MainWindow::ClockSettingsShows()
    {
        std::wstring shows{};
        auto const& settings = seq::AppSettings::Current();

        Add(shows, static_cast<int64_t>(RootGrid().ActualTheme()));
        Add(shows, m_palette.Text2);

        // This sequence's first tempo.
        Add(shows, std::format(L"{:g}", m_doc.Tempo.empty() ? 120.0 : m_doc.Tempo.front().BeatsPerMinute));

        auto const& follow = settings.FollowClock();
        Add(shows, std::format(L"{} {}", follow.Enabled, follow.Group));
        Add(shows, follow.EndpointId);
        Add(shows, follow.EndpointName);

        auto const& timeCode = settings.TimeCode();
        Add(shows, std::format(L"{} {} {}", timeCode.Enabled, timeCode.Group, timeCode.Rate));
        Add(shows, timeCode.EndpointId);
        Add(shows, timeCode.EndpointName);
        Add(shows, timeCode.Start);

        Add(shows, std::format(L"{} {}", settings.ApplyDeviceOffsets(), settings.StopAtSongEnd()));

        // The devices that get the clock, less the groups Studio setup turned off.
        for (auto const& output : settings.ClockOutputs())
        {
            Add(shows, output.EndpointId);
            Add(shows, output.EndpointName);
            Add(shows, output.Group);
        }

        for (auto const& port : SavedPortSwitches())
        {
            Add(shows, port.Endpoint);
            Add(shows, std::format(L"{} {} {}", port.Group, port.PlayTo, port.RecordFrom));
        }

        // The device lists.
        Add(shows, L"devices");

        for (auto const& summary : m_directory->Snapshot())
        {
            auto const& live = summary.Live;
            Add(shows, live.EndpointDeviceId);
            Add(shows, live.Name);
            Add(shows, live.Description);
            AddFlags(shows, live.SourceGroups);
            AddFlags(shows, live.DestinationGroups);

            for (size_t group = 0; group < live.SourceGroupNames.size(); ++group)
            {
                Add(shows, live.SourceGroupNames[group]);
                Add(shows, live.DestinationGroupNames[group]);
            }
        }

        return shows;
    }

    std::wstring MainWindow::RemoteSettingsShows()
    {
        std::wstring shows{};

        Add(shows, static_cast<int64_t>(RootGrid().ActualTheme()));
        Add(shows, m_palette.Text2);
        Add(shows, seq::AppSettings::Current().RemoteControlEnabled() ? 1 : 0);
        return shows;
    }
}
