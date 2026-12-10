// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Record performance (design section 68): File > Record performance and the transport button, the
// status bar, the working file kept while recording, and saving each Play to Stop as a MIDI file in
// the Performances folder. The engine and the input threads fill a PerformanceTap; this window
// empties it on a timer into a PerformanceRecorder (PerformanceRecorder.h), which does the rest.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DialogParts.h"
#include "LiveTranspose.h"
#include "MidiAppFileIo.h"
#include "PerformanceRecorder.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace dialogparts;

    // The file a recording is written to as it goes, so a crash or a power cut loses at most a
    // second of it. Kept open with no sharing, so a window that starts meanwhile can't take it for
    // one left behind. Written to off the window's thread, one write at a time.
    struct PerformanceWorkingFile
    {
        std::mutex Lock{};
        std::vector<uint8_t> Waiting{};

        std::mutex WriteLock{};
        wil::unique_hfile Handle{};
        std::wstring Path{};
        bool Failed{ false };
    };

    namespace
    {
        constexpr auto PerformanceTimerInterval = std::chrono::milliseconds{ 250 };
        constexpr auto WorkingFileInterval = std::chrono::seconds{ 1 };
        constexpr wchar_t WorkingFileExtension[] = L".seqperf";

        // %LOCALAPPDATA%\Microsoft\Windows MIDI Sequencer\Unfinished performances
        std::wstring WorkingFolder()
        {
            wil::unique_cotaskmem_string local{};

            if (FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local)))
            {
                return {};
            }

            auto const folder = std::filesystem::path{ local.get() } / L"Microsoft" / L"Windows MIDI Sequencer" / L"Unfinished performances";
            std::error_code error{};
            std::filesystem::create_directories(folder, error);
            return folder.wstring();
        }

        bool WriteAll(_In_ HANDLE handle, _In_ std::span<uint8_t const> bytes) noexcept
        {
            while (!bytes.empty())
            {
                DWORD written{ 0 };
                auto const chunk = static_cast<DWORD>(std::min<size_t>(bytes.size(), 1 << 20));

                if (!::WriteFile(handle, bytes.data(), chunk, &written, nullptr) || written == 0)
                {
                    return false;
                }

                bytes = bytes.subspan(written);
            }

            return true;
        }

        // Deletes the file when its handle closes.
        void DeleteOnClose(_In_ HANDLE handle) noexcept
        {
            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            ::SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition));
        }

        // Writes what's waiting. Any thread.
        void WriteWaiting(_In_ PerformanceWorkingFile& working) noexcept
        {
            try
            {
                std::scoped_lock write{ working.WriteLock };
                std::vector<uint8_t> bytes{};

                {
                    std::scoped_lock guard{ working.Lock };
                    bytes.swap(working.Waiting);
                }

                if (bytes.empty() || !working.Handle || working.Failed)
                {
                    return;
                }

                if (!WriteAll(working.Handle.get(), bytes))
                {
                    working.Failed = true;
                }
            }
            catch (...)
            {
                working.Failed = true;
            }
        }

        seq::PerformanceTime LocalTimeNow() noexcept
        {
            SYSTEMTIME now{};
            ::GetLocalTime(&now);
            return seq::PerformanceTime{ now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond };
        }

        // "03:12", or "1:03:12" past an hour.
        std::wstring ElapsedText(_In_ uint64_t ticks, _In_ uint64_t ticksPerSecond)
        {
            auto const seconds = ticksPerSecond == 0 ? 0 : ticks / ticksPerSecond;
            auto const hours = seconds / 3600;

            return hours > 0
                ? std::format(L"{}:{:02}:{:02}", hours, (seconds / 60) % 60, seconds % 60)
                : std::format(L"{:02}:{:02}", seconds / 60, seconds % 60);
        }

        std::wstring MarkerText(_In_ seq::PerformanceEvent const& event)
        {
            switch (event.Marker)
            {
            case seq::PerformanceMarkerKind::Scene:
            {
                auto const name = !event.Text.empty() ? event.Text : std::wstring{ res::FormatString(L"SceneNumberFormat", event.Amount + 1) };
                return std::wstring{ res::FormatString(L"PerformanceMarkerSceneFormat", name) };
            }

            case seq::PerformanceMarkerKind::Transpose:
            case seq::PerformanceMarkerKind::TransposeSteps:
                return event.Amount == 0
                    ? std::wstring{ res::GetString(L"PerformanceMarkerNoTranspose") }
                    : std::wstring{ res::FormatString(L"PerformanceMarkerTransposeFormat",
                        MainWindow::LiveTransposeAmountLabel(event.Amount, event.Marker == seq::PerformanceMarkerKind::TransposeSteps)) };

            case seq::PerformanceMarkerKind::Jump:
                return std::wstring{ res::GetString(L"PerformanceMarkerJump") };

            case seq::PerformanceMarkerKind::Effect:
                return std::wstring{ MainWindow::PerformanceEffectName(event.Amount) };

            case seq::PerformanceMarkerKind::State:
                return std::wstring{ res::FormatString(L"PerformanceMarkerStateFormat", event.Text) };

            case seq::PerformanceMarkerKind::Chord:
                return event.Text.empty()
                    ? std::wstring{ res::GetString(L"PerformanceMarkerRowChords") }
                    : std::wstring{ res::FormatString(L"PerformanceMarkerChordFormat", event.Text) };

            default:
                return event.Text;
            }
        }

        struct PerformanceSaved
        {
            std::wstring Path{};
            bool NothingPlayed{ false };
            bool Succeeded{ false };
        };

        // Writes the file, under a name nothing has yet. Any thread.
        PerformanceSaved SavePerformance(_In_ seq::PerformanceRecording const& recording, _In_ std::wstring const& folder, _In_ std::wstring const& untitled)
        {
            PerformanceSaved saved{};

            if (recording.Messages.empty())
            {
                saved.NothingPlayed = true;
                return saved;
            }

            auto const file = seq::WritePerformanceFile(recording);

            if (!file.Succeeded || folder.empty())
            {
                return saved;
            }

            std::error_code error{};
            std::filesystem::create_directories(folder, error);

            std::filesystem::path const name{ seq::PerformanceFileName(recording.SequenceName, untitled, recording.StartedAt, recording.Format) };
            auto path = std::filesystem::path{ folder } / name;

            for (int copy = 2; std::filesystem::exists(path, error) && copy < 1000; ++copy)
            {
                path = std::filesystem::path{ folder } / (name.stem().wstring() + std::format(L" ({})", copy) + name.extension().wstring());
            }

            if (midiapp::WriteFileBytes(path.wstring(), std::span<uint8_t const>{ file.Bytes }).Error != ERROR_SUCCESS)
            {
                return saved;
            }

            saved.Path = path.wstring();
            saved.Succeeded = true;
            return saved;
        }

        // Done with the working file: gone once the recording is safe, kept for the next start
        // when it isn't. Any thread.
        void CloseWorkingFile(_In_ std::shared_ptr<PerformanceWorkingFile> const& working, _In_ bool saved) noexcept
        {
            if (working == nullptr)
            {
                return;
            }

            WriteWaiting(*working);

            try
            {
                std::scoped_lock write{ working->WriteLock };

                if (working->Handle && saved)
                {
                    DeleteOnClose(working->Handle.get());
                }

                working->Handle.reset();
            }
            catch (...)
            {
            }
        }
    }

    // ---------------------------------------------------------------- turning it on and off

    _Use_decl_annotations_
    void MainWindow::OnPerformanceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            InvokeApplicationCommand(L"record.recordPerformance", commandkit::Source::Button, { .On = IsChecked(PerformanceToggle()) });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn performance recording on or off.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRecordPerformanceMenuClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            InvokeApplicationCommand(L"record.recordPerformance", commandkit::Source::Menu, { .On = MenuRecordPerformanceItem().IsChecked() });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn performance recording on or off.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetRecordPerformance(bool on) noexcept
    {
        try
        {
            if (on != m_performanceOn)
            {
                m_performanceOn = on;

                if (on)
                {
                    auto const tap = std::make_shared<seq::PerformanceTap>();
                    m_performanceTap.store(tap);

                    // While stopped, it waits for Play. While playing, the engine starts it now.
                    if (m_engine != nullptr)
                    {
                        m_engine->SetPerformanceTap(tap);
                    }

                    if (m_performanceTimer == nullptr)
                    {
                        m_performanceTimer = DispatcherQueue().CreateTimer();
                        m_performanceTimer.Interval(PerformanceTimerInterval);
                        m_performanceTimer.Tick([weak = get_weak()](auto&&, auto&&)
                        {
                            if (auto strong = weak.get())
                            {
                                strong->DrainPerformance();
                                strong->UpdatePerformanceStatus();
                            }
                        });
                    }

                    m_performanceTimer.Start();
                }
                else
                {
                    // Taken away while playing, the engine ends the recording now.
                    if (m_engine != nullptr)
                    {
                        m_engine->SetPerformanceTap(nullptr);
                    }

                    DrainPerformance();

                    if (m_performance.IsRecording())
                    {
                        EndPerformance(midi2::MidiClock::Now());
                    }

                    m_performanceTap.store(nullptr);

                    if (m_performanceTimer != nullptr)
                    {
                        m_performanceTimer.Stop();
                    }
                }
            }

            if (IsChecked(PerformanceToggle()) != on)
            {
                PerformanceToggle().IsChecked(on);
            }

            if (MenuRecordPerformanceItem().IsChecked() != on)
            {
                MenuRecordPerformanceItem().IsChecked(on);
            }

            UpdatePerformanceStatus();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn performance recording on or off.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Changing live performance recording threw.");
    }

    // ---------------------------------------------------------------- recording

    _Use_decl_annotations_
    void MainWindow::TapPerformance(std::wstring const& trackId, seq::TrackDestination const& destination, uint32_t const* words, uint8_t wordCount) noexcept
    {
        try
        {
            auto const tap = m_performanceTap.load();

            if (tap == nullptr || destination.Endpoint.IsEmpty() || words == nullptr || wordCount == 0 || wordCount > 4)
            {
                return;
            }

            seq::PerformanceEvent event{};
            event.Kind = seq::PerformanceEventKind::Message;
            event.Timestamp = midi2::MidiClock::Now();
            event.TrackId = trackId;
            event.WordCount = wordCount;
            std::copy_n(words, wordCount, event.Words.begin());
            seq::ApplyDestination(destination, event.Words, wordCount);
            tap->Add(std::move(event));
        }
        catch (...)
        {
        }
    }

    void MainWindow::DrainPerformance() noexcept
    {
        try
        {
            auto const tap = m_performanceTap.load();

            if (tap == nullptr)
            {
                return;
            }

            for (auto& event : tap->Take())
            {
                switch (event.Kind)
                {
                case seq::PerformanceEventKind::Start:
                    // One file per Play to Stop.
                    if (m_performance.IsRecording())
                    {
                        EndPerformance(event.Timestamp);
                    }

                    BeginPerformance(event.Timestamp);
                    break;

                case seq::PerformanceEventKind::Stop:
                    if (m_performance.IsRecording())
                    {
                        EndPerformance(event.Timestamp);
                    }
                    break;

                case seq::PerformanceEventKind::Message:
                {
                    if (!m_performance.IsRecording())
                    {
                        break;
                    }

                    auto found = m_performanceTracks.find(event.TrackId);

                    // A track added while playing.
                    if (found == m_performanceTracks.end())
                    {
                        auto const track = seq::FindTrack(m_doc, event.TrackId);

                        if (track == nullptr || m_performanceTracks.size() >= seq::MaximumPerformanceTracks)
                        {
                            break;
                        }

                        PerformanceTrackInfo info{};
                        info.Track = seq::PerformanceTrack{ track->Id, track->Name, track->Destination.Endpoint.Name };
                        info.Endpoint = track->Destination.Endpoint;
                        info.GroupsOff = GroupsTurnedOff(info.Endpoint, true);
                        found = m_performanceTracks.emplace(track->Id, std::move(info)).first;
                    }

                    // Nothing goes to a group with Play to off in Studio setup, so nothing is kept for it.
                    auto const group = (event.Words[0] >> 24) & 0x0F;

                    if (found->second.Endpoint.IsEmpty() || (found->second.GroupsOff & (1u << group)) != 0)
                    {
                        break;
                    }

                    if (!m_performance.HasTrack(event.TrackId))
                    {
                        m_performance.AddTrack(found->second.Track);
                    }

                    m_performance.Add(event);
                    break;
                }

                case seq::PerformanceEventKind::Marker:
                    event.Text = MarkerText(event);
                    m_performance.Add(event);
                    break;

                default:
                    m_performance.Add(event);
                    break;
                }
            }

            if (m_performance.IsRecording() && std::chrono::steady_clock::now() - m_performanceFlushedAt >= WorkingFileInterval)
            {
                FlushPerformance();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to record the performance.")
    }

    _Use_decl_annotations_
    void MainWindow::BeginPerformance(uint64_t startTimestamp)
    {
        // The tracks as they play, the Key and chords row's own included, with their devices.
        m_performanceTracks.clear();

        seq::ForEachTrack(*PlayableSequence(), [this](seq::Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                PerformanceTrackInfo info{};
                info.Track = seq::PerformanceTrack{ track.Id, track.Name, track.Destination.Endpoint.Name };
                info.Endpoint = track.Destination.Endpoint;
                info.GroupsOff = GroupsTurnedOff(info.Endpoint, true);
                m_performanceTracks.emplace(track.Id, std::move(info));
            }

            return true;
        });

        seq::PerformanceRecording header{};
        header.SequenceName = m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name;
        header.Format = seq::AppSettings::Current().PerformanceAsClipFile() ? seq::PerformanceFileFormat::ClipFile : seq::PerformanceFileFormat::StandardMidiFile;
        header.TicksPerSecond = midi2::MidiClock::TimestampFrequency();
        header.StartTimestamp = startTimestamp;
        header.StartedAt = LocalTimeNow();
        m_performance.Begin(header);

        // The working file. Without one, the recording still goes on; it just isn't safe from a crash.
        m_performanceWorking.reset();

        if (auto const folder = WorkingFolder(); !folder.empty())
        {
            auto working = std::make_shared<PerformanceWorkingFile>();
            working->Path = (std::filesystem::path{ folder } /
                std::format(L"{}-{}{}", ::GetCurrentProcessId(), startTimestamp, WorkingFileExtension)).wstring();
            working->Handle.reset(::CreateFileW(working->Path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));

            if (working->Handle)
            {
                m_performanceWorking = std::move(working);
            }
        }

        m_performanceFlushedAt = std::chrono::steady_clock::now();
        m_performanceSavedPath.clear();
        PerformanceSavedStatus().Visibility(xaml::Visibility::Collapsed);
        FlushPerformance();
    }

    void MainWindow::FlushPerformance() noexcept
    {
        try
        {
            m_performanceFlushedAt = std::chrono::steady_clock::now();

            auto const working = m_performanceWorking;
            auto bytes = m_performance.TakeWorkingBytes();

            if (working == nullptr || bytes.empty())
            {
                return;
            }

            {
                std::scoped_lock guard{ working->Lock };
                working->Waiting.insert(working->Waiting.end(), bytes.begin(), bytes.end());
            }

            // The write waits its turn behind any still going.
            ::midisequencer::RunOnBackgroundAsync([working]() { WriteWaiting(*working); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep the performance safe.")
    }

    _Use_decl_annotations_
    void MainWindow::EndPerformance(uint64_t stopTimestamp) noexcept
    {
        try
        {
            m_performance.End(stopTimestamp);

            // What's left goes into the working file first, so a crash while saving loses nothing.
            FlushPerformance();

            auto recording = std::make_shared<seq::PerformanceRecording>(m_performance.Take());
            auto working = std::move(m_performanceWorking);
            auto const folder = PerformanceFolderPath();
            auto const untitled = std::wstring{ res::GetString(L"UntitledSequence") };

            // Closing: saved now, while there's still a process to do it.
            if (m_closing)
            {
                auto const saved = SavePerformance(*recording, folder, untitled);
                CloseWorkingFile(working, saved.Succeeded || saved.NothingPlayed);
                return;
            }

            ShowMessage(res::GetString(L"PerformanceSaving"));

            [](auto strong, std::shared_ptr<seq::PerformanceRecording> recording, std::shared_ptr<PerformanceWorkingFile> working,
                std::wstring folder, std::wstring untitled) -> winrt::fire_and_forget
            {
                try
                {
                    PerformanceSaved saved{};

                    co_await ::midisequencer::RunOnBackgroundAsync([&]()
                    {
                        saved = SavePerformance(*recording, folder, untitled);
                        CloseWorkingFile(working, saved.Succeeded || saved.NothingPlayed);
                    });

                    if (strong->m_closing)
                    {
                        co_return;
                    }

                    if (saved.NothingPlayed)
                    {
                        strong->ShowMessage(res::GetString(L"PerformanceNothingPlayed"));
                    }
                    else if (!saved.Succeeded)
                    {
                        strong->ShowMessage(res::FormatString(L"PerformanceSaveFailedFormat", folder));
                    }
                    else
                    {
                        strong->m_performanceSavedPath = saved.Path;
                        strong->PerformanceSavedText().Text(res::GetString(L"PerformanceSaved"));
                        automation::AutomationProperties::SetName(strong->PerformanceSavedText(),
                            res::FormatString(L"PerformanceSavedFormat", std::filesystem::path{ saved.Path }.filename().wstring()));
                        strong->PerformanceSavedStatus().Visibility(xaml::Visibility::Visible);
                        strong->ShowMessage(res::FormatString(L"PerformanceSavedFormat", std::filesystem::path{ saved.Path }.filename().wstring()));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to save the performance.")
            }(get_strong(), std::move(recording), std::move(working), folder, untitled);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the performance.")
    }

    void MainWindow::UpdatePerformanceStatus() noexcept
    {
        try
        {
            PerformanceStatus().Visibility(m_performanceOn || m_performance.IsRecording() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (m_performance.IsRecording())
            {
                auto const& recording = m_performance.Recording();
                auto const now = midi2::MidiClock::Now();
                auto const elapsed = now > recording.StartTimestamp ? now - recording.StartTimestamp : 0;
                PerformanceStatusText().Text(res::FormatString(L"PerformanceRecordingFormat", ElapsedText(elapsed, recording.TicksPerSecond)));
            }
            else
            {
                PerformanceStatusText().Text(res::GetString(L"PerformanceWaiting"));
            }

            UpdateStageView();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance recording.")
    }

    void MainWindow::FinishPerformanceAtClose() noexcept
    {
        try
        {
            if (m_performanceTimer != nullptr)
            {
                m_performanceTimer.Stop();
            }

            // The engine has stopped, so its Stop is in the tap.
            DrainPerformance();

            if (m_performance.IsRecording())
            {
                EndPerformance(midi2::MidiClock::Now());
            }

            m_performanceTap.store(nullptr);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the performance.")
    }

    // ---------------------------------------------------------------- where it went

    std::wstring MainWindow::PerformanceFolderPath() noexcept
    {
        try
        {
            auto const& chosen = seq::AppSettings::Current().PerformanceFolder();
            std::error_code error{};

            if (!chosen.empty() && std::filesystem::is_directory(chosen, error))
            {
                return chosen;
            }

            return DocumentsFolder(L"Windows MIDI Sequencer\\Performances");
        }
        catch (...)
        {
            return {};
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnOpenPerformanceFolderClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            // The folder, with the file just saved picked out when it's there.
            std::wstring arguments{};
            std::error_code error{};

            if (!m_performanceSavedPath.empty() && std::filesystem::exists(m_performanceSavedPath, error))
            {
                arguments = L"/select,\"" + m_performanceSavedPath + L"\"";
            }
            else
            {
                arguments = L"\"" + PerformanceFolderPath() + L"\"";
            }

            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOASYNC;
            info.lpVerb = L"open";
            info.lpFile = L"explorer.exe";
            info.lpParameters = arguments.c_str();
            info.nShow = SW_SHOWNORMAL;
            ::ShellExecuteExW(&info);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the performances folder.")
    }

    _Use_decl_annotations_
    void MainWindow::OnOpenPerformanceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            // In a window of its own, so the sequence playing here isn't touched.
            if (!m_performanceSavedPath.empty())
            {
                OpenInNewWindow(m_performanceSavedPath);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the performance.")
    }

    _Use_decl_annotations_
    void MainWindow::OnDismissPerformanceSavedClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            PerformanceSavedStatus().Visibility(xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the saved performance's note.")
    }

    // ---------------------------------------------------------------- settings

    _Use_decl_annotations_
    void MainWindow::OnPerformanceSettingsClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            ShowPerformanceSettings();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance recording settings.")
    }

    void MainWindow::ShowPerformanceSettings()
    {
        try
        {
            auto const root = Content() != nullptr ? Content().XamlRoot() : nullptr;
            auto context = ReadApplicationCommandContext(root);

            // The menu item predates command results. Its settings belong to the PC, not to the
            // song, so they still apply when a different song opens while the dialog is up.
            context.Document = seq::NoDocument;
            ShowPerformanceSettings(root, std::move(context), seq::CommandCompletion{});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance recording settings.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowPerformanceSettings(xaml::XamlRoot const& root, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        auto const show = [](winrt::weak_ref<MainWindow> weak, xaml::XamlRoot root, seq::CommandContext context, seq::CommandCompletion complete) -> winrt::fire_and_forget
        {
            try
            {
                auto strong = weak.get();

                if (strong == nullptr || strong->m_closing)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (root == nullptr || root.Content() == nullptr)
                {
                    complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
                    co_return;
                }

                // The window or floating host the command came from has closed since.
                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (context.Document != seq::NoDocument && context.Document != strong->m_document.Id())
                {
                    complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
                    co_return;
                }

                auto& settings = seq::AppSettings::Current();
                auto const secondary = strong->BrushFor(strong->m_palette.Text2);

                controls::StackPanel panel{};
                panel.Spacing(6);
                panel.MaxWidth(460);

                panel.Children().Append(Note(res::GetString(L"PerformanceSettingsIntro"), secondary));

                // ---- where ----

                panel.Children().Append(Heading(res::GetString(L"PerformanceFolderTitle")));

                auto const chosen = std::make_shared<std::wstring>(settings.PerformanceFolder());

                controls::TextBlock folderText{};
                folderText.TextWrapping(xaml::TextWrapping::Wrap);
                folderText.IsTextSelectionEnabled(true);

                auto const showFolder = [weakText = winrt::make_weak(folderText), weak = strong->get_weak(), chosen]()
                {
                    auto const text = weakText.get();
                    auto const window = weak.get();

                    if (text && window)
                    {
                        text.Text(chosen->empty() ? window->DocumentsFolder(L"Windows MIDI Sequencer\\Performances") : *chosen);
                    }
                };

                showFolder();
                panel.Children().Append(folderText);

                controls::StackPanel buttons{};
                buttons.Orientation(controls::Orientation::Horizontal);
                buttons.Spacing(8);

                controls::Button change{};
                change.Content(winrt::box_value(res::GetString(L"PerformanceFolderChange")));
                buttons.Children().Append(change);

                controls::Button usual{};
                usual.Content(winrt::box_value(res::GetString(L"PerformanceFolderDefault")));
                buttons.Children().Append(usual);

                panel.Children().Append(buttons);

                change.Click([weak = strong->get_weak(), weakRoot = winrt::make_weak(root), chosen, showFolder](auto&&, auto&&)
                {
                    try
                    {
                        auto const window = weak.get();
                        auto const host = weakRoot.get();

                        if (window && host)
                        {
                            // The picker reports its own failures, and belongs to the window the
                            // dialog is in.
                            std::wstring picked{};
                            auto const result = window->ShowFileDialogInRoot(host, false, {}, {}, picked, true, chosen->empty() ? window->PerformanceFolderPath() : *chosen);

                            if (result.IsDone() && !picked.empty())
                            {
                                *chosen = picked;
                                showFolder();
                            }
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to choose the performances folder.")
                });

                usual.Click([chosen, showFolder](auto&&, auto&&)
                {
                    chosen->clear();
                    showFolder();
                });

                // ---- what kind of file ----

                panel.Children().Append(Heading(res::GetString(L"PerformanceFormatTitle")));

                controls::RadioButton standard{};
                standard.GroupName(L"PerformanceFormat");
                standard.Content(winrt::box_value(res::GetString(L"PerformanceFormatStandard")));
                standard.IsChecked(!settings.PerformanceAsClipFile());
                panel.Children().Append(standard);
                panel.Children().Append(Note(res::GetString(L"PerformanceFormatStandardHelp"), secondary));

                controls::RadioButton clip{};
                clip.GroupName(L"PerformanceFormat");
                clip.Content(winrt::box_value(res::GetString(L"PerformanceFormatClip")));
                clip.IsChecked(settings.PerformanceAsClipFile());
                panel.Children().Append(clip);
                panel.Children().Append(Note(res::GetString(L"PerformanceFormatClipHelp"), secondary));

                controls::ContentDialog dialog{};
                dialog.XamlRoot(root);
                dialog.Title(winrt::box_value(res::GetString(L"PerformanceSettingsTitle")));
                dialog.Content(panel);
                dialog.PrimaryButtonText(res::GetString(L"DialogDone"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(strong->RootGrid().ActualTheme());

                // A host that closes under the dialog takes the dialog with it, so the command still
                // gets its answer.
                xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};

                if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                {
                    hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            if (auto const shown = weakDialog.get())
                            {
                                shown.Hide();
                            }
                        }
                        CATCH_LOG()
                    });
                }

                // The window can close while the dialog is up. The dialog doesn't keep it open.
                strong = nullptr;

                auto const result = co_await dialog.ShowAsync();
                hostUnloaded.revoke();

                strong = weak.get();

                if (strong == nullptr || strong->m_closing || !strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (result != controls::ContentDialogResult::Primary)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    co_return;
                }

                // The settings belong to the PC, so they apply even when a different song opened
                // while the dialog was up.
                settings.PerformanceFolder(*chosen);
                settings.PerformanceAsClipFile(IsChecked(clip));

                complete(seq::CommandDone());
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance recording settings.")

            // Every other way out has answered already, so a completion still waiting here means
            // something threw.
            if (complete)
            {
                try
                {
                    auto const window = weak.get();
                    complete(window == nullptr || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Showing the performance recording settings failed."));
                }
                CATCH_LOG()
            }
        };

        try
        {
            show(get_weak(), root, std::move(context), complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting the performance recording settings failed."));
            }
            CATCH_LOG()
        }
    }

    // ---------------------------------------------------------------- after a crash

    winrt::fire_and_forget MainWindow::OfferUnfinishedPerformancesAsync()
    {
        auto strong = get_strong();

        try
        {
            if (m_offeredUnfinishedPerformances)
            {
                co_return;
            }

            m_offeredUnfinishedPerformances = true;

            winrt::apartment_context ui{};

            // Once the window is up and has settled, so the question isn't the first thing in the way.
            co_await winrt::resume_after(std::chrono::seconds{ 2 });
            co_await ui;

            if (m_closing)
            {
                co_return;
            }

            // Working files this window can open: ones in use by a window that's recording can't be.
            struct Unfinished
            {
                wil::unique_hfile Handle{};
                std::optional<seq::PerformanceRecording> Recording{};
            };

            std::vector<std::shared_ptr<Unfinished>> unfinished{};

            co_await ::midisequencer::RunOnBackgroundAsync([&unfinished]()
            {
                auto const folder = WorkingFolder();
                std::error_code error{};

                if (folder.empty() || !std::filesystem::is_directory(folder, error))
                {
                    return;
                }

                for (auto const& entry : std::filesystem::directory_iterator{ folder, error })
                {
                    if (unfinished.size() >= 16)
                    {
                        break;
                    }

                    if (!entry.is_regular_file(error) || _wcsicmp(entry.path().extension().c_str(), WorkingFileExtension) != 0)
                    {
                        continue;
                    }

                    auto item = std::make_shared<Unfinished>();
                    item->Handle.reset(::CreateFileW(entry.path().c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));

                    if (!item->Handle)
                    {
                        continue;
                    }

                    LARGE_INTEGER size{};

                    if (!::GetFileSizeEx(item->Handle.get(), &size) || size.QuadPart < 0 ||
                        static_cast<uint64_t>(size.QuadPart) > seq::MaximumPerformanceWorkingFileBytes)
                    {
                        continue;
                    }

                    std::vector<uint8_t> bytes(static_cast<size_t>(size.QuadPart));
                    DWORD read{ 0 };

                    if (!bytes.empty() && (!::ReadFile(item->Handle.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) || read != bytes.size()))
                    {
                        continue;
                    }

                    item->Recording = seq::ReadPerformanceWorkingFile(bytes);

                    // Not one of ours, or nothing in it: it goes.
                    if (!item->Recording.has_value() || item->Recording->Messages.empty())
                    {
                        DeleteOnClose(item->Handle.get());
                        item->Handle.reset();
                        continue;
                    }

                    unfinished.push_back(std::move(item));
                }
            });

            for (auto& item : unfinished)
            {
                if (m_closing)
                {
                    co_return;
                }

                auto const& recording = *item->Recording;
                auto const started = std::format(L"{:04}-{:02}-{:02} {:02}:{:02}",
                    recording.StartedAt.Year, recording.StartedAt.Month, recording.StartedAt.Day, recording.StartedAt.Hour, recording.StartedAt.Minute);

                auto const secondary = BrushFor(m_palette.Text2);
                controls::StackPanel panel{};
                panel.Spacing(8);
                panel.MaxWidth(460);
                controls::TextBlock body{};
                body.Text(res::FormatString(L"PerformanceUnfinishedBodyFormat", recording.SequenceName, started));
                body.TextWrapping(xaml::TextWrapping::Wrap);
                panel.Children().Append(body);
                panel.Children().Append(Note(res::GetString(L"PerformanceUnfinishedHelp"), secondary));

                controls::ContentDialog dialog{};
                dialog.XamlRoot(Content().XamlRoot());
                dialog.Title(winrt::box_value(res::GetString(L"PerformanceUnfinishedTitle")));
                dialog.Content(panel);
                dialog.PrimaryButtonText(res::GetString(L"PerformanceUnfinishedFinish"));
                dialog.SecondaryButtonText(res::GetString(L"PerformanceUnfinishedDiscard"));
                dialog.CloseButtonText(res::GetString(L"PerformanceUnfinishedLater"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(RootGrid().ActualTheme());

                auto result = controls::ContentDialogResult::None;

                try
                {
                    result = co_await dialog.ShowAsync();
                }
                catch (...)
                {
                    // Another dialog is open. It's asked again next time the app starts.
                    co_return;
                }

                if (result == controls::ContentDialogResult::Primary)
                {
                    auto const folder = PerformanceFolderPath();
                    auto const untitled = std::wstring{ res::GetString(L"UntitledSequence") };
                    PerformanceSaved saved{};

                    co_await ::midisequencer::RunOnBackgroundAsync([&]()
                    {
                        saved = SavePerformance(*item->Recording, folder, untitled);

                        if (saved.Succeeded)
                        {
                            DeleteOnClose(item->Handle.get());
                        }

                        item->Handle.reset();
                    });

                    if (m_closing)
                    {
                        co_return;
                    }

                    if (saved.Succeeded)
                    {
                        m_performanceSavedPath = saved.Path;
                        PerformanceSavedText().Text(res::GetString(L"PerformanceSaved"));
                        PerformanceSavedStatus().Visibility(xaml::Visibility::Visible);
                        ShowMessage(res::FormatString(L"PerformanceSavedFormat", std::filesystem::path{ saved.Path }.filename().wstring()));
                    }
                    else
                    {
                        ShowMessage(res::FormatString(L"PerformanceSaveFailedFormat", folder));
                    }
                }
                else if (result == controls::ContentDialogResult::Secondary)
                {
                    DeleteOnClose(item->Handle.get());
                    item->Handle.reset();
                }
                else
                {
                    item->Handle.reset();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to offer to finish a performance recording.")
    }
}
