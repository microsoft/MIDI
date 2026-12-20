// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DocumentFiles.h"
#include "Harmony.h"
#include "LyricStreams.h"
#include "MidiClipFile.h"
#include "SampleSequence.h"
#include "SequenceSerializer.h"
#include "SequencePack.h"
#include "StandardMidiFileBridge.h"
#include "StringResources.h"
#include "SettingsView.h"

#include "midi_file_smf_reader.h"

#include <future>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace documentfiles
    {
        // A sequence file is JSON text; far above anything a person makes, and still finite.
        constexpr uint64_t MaximumSequenceFileBytes = 512ull * 1024 * 1024;
        constexpr uint64_t MaximumClipFileBytes = 256ull * 1024 * 1024;

        _Use_decl_annotations_
        std::wstring FileStem(std::wstring const& path)
        {
            try
            {
                return std::filesystem::path{ path }.stem().wstring();
            }
            catch (...)
            {
                return {};
            }
        }

        // A name that's safe as part of a file name.
        _Use_decl_annotations_
        std::wstring SafeFileName(std::wstring name)
        {
            for (auto& c : name)
            {
                if (c < 32 || wcschr(L"<>:\"/\\|?*", c) != nullptr)
                {
                    c = L'_';
                }
            }

            while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
            {
                name.pop_back();
            }

            if (name.size() > 100)
            {
                name.resize(100);
            }

            return name.empty() ? std::wstring{ L"Sequence" } : name;
        }

        _Use_decl_annotations_
        bool IsDefaultTempo(seq::Sequence const& sequence) noexcept
        {
            return sequence.Tempo.size() == 1 && std::abs(sequence.Tempo[0].BeatsPerMinute - 120.0) < 0.0001 &&
                sequence.Meter.size() == 1 && sequence.Meter[0].Numerator == 4 && sequence.Meter[0].Denominator == 4;
        }

        // Tempo and meter from an imported file, as a sequence keeps them: no more than it keeps,
        // each in range, in order, from the start. A tempo far out of range would play every note
        // at once, and opening the saved sequence again would change it.
        void BoundImportedTiming(_Inout_ std::vector<seq::TempoPoint>& tempo, _Inout_ std::vector<seq::MeterChange>& meter)
        {
            seq::SequenceLimits const limits{};
            auto const hadTempo = !tempo.empty();
            auto const hadMeter = !meter.empty();

            if (tempo.size() > limits.MaximumTempoPoints)
            {
                tempo.resize(limits.MaximumTempoPoints);
            }

            if (meter.size() > limits.MaximumTempoPoints)
            {
                meter.resize(limits.MaximumTempoPoints);
            }

            seq::Sequence bounds{};
            bounds.Tempo = std::move(tempo);
            bounds.Meter = std::move(meter);
            seq::NormalizeSequence(bounds);

            // A file that said nothing about one still says nothing: the sequence keeps its own.
            tempo = hadTempo ? std::move(bounds.Tempo) : std::vector<seq::TempoPoint>{};
            meter = hadMeter ? std::move(bounds.Meter) : std::vector<seq::MeterChange>{};
        }
    }

    using namespace documentfiles;

    // ---------------------------------------------------------------- new and open

    seq::CommandResult MainWindow::NewDocument() noexcept
    {
        try
        {
            seq::Sequence doc{};

            for (int scene = 0; scene < 4; ++scene)
            {
                doc.Scenes.push_back(seq::Scene{ seq::NewId(L"s"), std::wstring{}, nullptr });
            }

            auto track = seq::MakeTrack(doc, std::wstring{ res::GetString(L"DefaultTrackName") } + L" 1", false);
            track.Color = seq::TrackColorSwatches()[5];
            track.Destination.Channel = 0;
            track.Slots.resize(doc.Scenes.size());

            // An empty clip, ready to draw in, so the first thing on screen is somewhere to start.
            auto clip = seq::MakeNotesClip(std::wstring{ res::GetString(L"DefaultClipName") } + L" 1", seq::TicksPerQuarterNote * 16);
            clip.Origin = seq::ClipOrigin::Drawn;
            track.Timeline.push_back(seq::Placement{ clip.Id, 0, 0 });

            doc.Tracks.push_back(std::move(track));
            doc.Clips.push_back(std::move(clip));

            if (seq::AppSettings::Current().KeyAndChordsInNewSequences())
            {
                doc.Harmony = seq::NewHarmonyTrack();
            }

            seq::NormalizeSequence(doc);
            return SwitchSong(seq::SongSource::New, std::move(doc), std::wstring{}, seq::SequenceReadResult{});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start a new sequence.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Creating the sequence threw.");
    }

    seq::CommandResult MainWindow::OpenSample() noexcept
    {
        try
        {
            seq::SampleText text{};
            text.SequenceName = res::GetString(L"SampleSequenceName");
            text.SceneIntro = res::GetString(L"SampleSceneIntro");
            text.SceneGroove = res::GetString(L"SampleSceneGroove");
            text.SceneBreak = res::GetString(L"SampleSceneBreak");
            text.SceneDrop = res::GetString(L"SampleSceneDrop");
            text.SceneOutro = res::GetString(L"SampleSceneOutro");
            text.Drums = res::GetString(L"SampleDrums");
            text.Synths = res::GetString(L"SampleSynths");
            text.Bass = res::GetString(L"SampleBass");
            text.Pad = res::GetString(L"SamplePad");
            text.Arp = res::GetString(L"SampleArp");
            text.Texture = res::GetString(L"SampleTexture");
            text.Keys = res::GetString(L"SampleKeys");
            text.Rhodes = res::GetString(L"SampleRhodes");
            text.Organ = res::GetString(L"SampleOrgan");
            text.Lead = res::GetString(L"SampleLead");
            text.Chords = res::GetString(L"SampleChords");
            text.BeatA = res::GetString(L"SampleBeatA");
            text.BeatB = res::GetString(L"SampleBeatB");
            text.BeatFill = res::GetString(L"SampleBeatFill");
            text.BassLineA = res::GetString(L"SampleBassLineA");
            text.BassLineB = res::GetString(L"SampleBassLineB");
            text.PadIntro = res::GetString(L"SamplePadIntro");
            text.PadChords = res::GetString(L"SamplePadChords");
            text.PadSwell = res::GetString(L"SamplePadSwell");
            text.EuclidFive = res::GetString(L"SampleEuclidFive");
            text.EuclidSeven = res::GetString(L"SampleEuclidSeven");
            text.Wander = res::GetString(L"SampleWander");
            text.Drift = res::GetString(L"SampleDrift");
            text.Comping = res::GetString(L"SampleComping");
            text.OrganPads = res::GetString(L"SampleOrganPads");
            text.LeadHook = res::GetString(L"SampleLeadHook");
            text.Stabs = res::GetString(L"SampleStabs");
            text.TagFilterOpens = res::GetString(L"SampleTagFilterOpens");
            text.TagRetake = res::GetString(L"SampleTagRetake");

            // The synth when it's been found; otherwise the tracks get it once it is.
            seq::EndpointRef synth{};

            if (auto const found = m_directory->Resolve(seq::EndpointRef{ L"", m_directory->SynthEndpointId() }); found.has_value())
            {
                synth = seq::EndpointDirectory::MakeRef(found->Live);
            }

            return SwitchSong(seq::SongSource::Sample, seq::MakeSampleSequence(text, synth), std::wstring{}, seq::SequenceReadResult{});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the sample sequence.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Opening the sample threw.");
    }

    void MainWindow::EnsureSongReplacementSubscriptions()
    {
        if (m_songReplacementSubscribed)
        {
            return;
        }

        // Install all the consumers together, before the first switch can change the document.
        // Weak references keep these subscriptions from keeping the window alive.
        seq::SongReplacedNotifier subscribers{};
        auto const weak = get_weak();

        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                strong->RebuildLayout();
            }
        });

        // Publication belongs to the application, not to any view subscription.
        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                strong->Publish();
            }
        });

        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                strong->OpenFirstClipInEditor();
                strong->RebuildHeaders();
            }
        });

        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                strong->RefreshMixer();
            }
        });

        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                // Keep an open Event list window and its filters, but replace its song snapshot now.
                strong->RefreshEventList();
            }
        });

        // Connection preparation also stays application-owned, in its existing order.
        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                auto const fromFile = seq::SongComesFromFile(replaced.Source);

                if (fromFile)
                {
                    strong->PrepareConnectionsAsync();
                }
                else
                {
                    strong->RefreshEndpoints();
                }
            }
        });

        subscribers.Add([weak](seq::SongReplaced const& replaced)
        {
            if (auto strong = weak.get(); strong != nullptr && !strong->m_closing && strong->m_document.Id() == replaced.After)
            {
                strong->UpdateTitle();
                strong->UpdateSavedState();
                strong->UpdateUndoButtons();

                if (!seq::SongComesFromFile(replaced.Source))
                {
                    strong->UpdateTransport();
                }

                // The toolbar displays, Mixer values and the existing Stage view.
                strong->UpdateDisplays(0);
            }
        });

        m_songReplaced = std::move(subscribers);
        m_songReplacementSubscribed = true;
    }

    seq::CommandResult MainWindow::PrepareSongTransition() noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (m_closing)
            {
                return seq::CommandCanceled(seq::CanceledReason::Closing);
            }

            auto result = m_sequencerSettingsPages ?
                m_sequencerSettingsPages->FinishColorEdit(true) : seq::CommandDone();
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (result.IsDone())
            {
                result = seq::PrepareSongTransition(
                    [this]() { return TryFinishEventListEdits(); },
                    [this]() { return TryFinishMixerEdits(); });
            }
            if (result.IsDone()) { result = TryFinishClipEditorEdits(); }
            if (!result.IsDone())
            {
                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"song.prepareTransition", result).c_str());
                ShowMessage(res::GetString(result.MessageKey));
                result.MessageShown = true;
            }
            return result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish pending song edits.")

        try
        {
            return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"song.prepareTransition threw");
        }
        catch (...)
        {
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SwitchSong(seq::SongSource source, seq::Sequence doc, std::wstring const& path, seq::SequenceReadResult const& result) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const switchingDocument = m_document.Id();
            auto const fromFile = seq::SongComesFromFile(source);

            if (fromFile && !result.Succeeded())
            {
                // A file from a newer version has its own message and its own command failure, so
                // a caller can tell it from a file that isn't a sequence.
                auto const newer = result.Status == seq::SequenceReadStatus::NewerFormat;
                auto key = newer ? L"NewerSequenceFileOneFormat" : L"OpenNotASequenceFormat";
                if (result.Status == seq::SequenceReadStatus::DamagedPack) { key = L"SequencePackDamaged"; }
                if (result.Status == seq::SequenceReadStatus::WrongPackKind) { key = L"SequencePackWrongKind"; }
                ShowMessage(res::FormatString(key, FileStem(path)));

                auto failed = seq::CommandFailed(newer ? L"CommandFailedOpenNewerFormat" : L"CommandFailedOpen", L"read status " + std::to_wstring(static_cast<int>(result.Status)));
                MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"song.switch", failed).c_str());
                return failed;
            }

            if (m_closing)
            {
                auto canceled = seq::CommandCanceled(seq::CanceledReason::Closing);
                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"song.switch", canceled).c_str());
                return canceled;
            }

            auto prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                return prepared;
            }

            EnsureSongReplacementSubscriptions();

            // The caller has made the save decision. Cancel anything still pending before the
            // old clip storage goes away, even when the next song happens to reuse its clip IDs.
            if (m_generatorTextTimer != nullptr)
            {
                m_generatorTextTimer.Stop();
            }

            m_generatorTextPending.reset();
            m_generatorTextClip.clear();
            m_mixerEdit = MixerEdit{};
            CloseEditor();
            ResetClipEditors();

            if (auto const manager = m_dockManager.get())
            {
                auto const version = m_version;
                auto const navigation = m_editorNavigation;
                auto retired = RetireShellClipEditors();
                if (m_closing) { retired = seq::CommandCanceled(seq::CanceledReason::Closing); }
                else if (m_document.Id() != switchingDocument) { retired = seq::CommandStale(seq::StaleReason::DocumentChanged); }
                else if (m_version != version) { retired = seq::CommandStale(seq::StaleReason::VersionChanged); }
                else if (m_dockManager.get() != manager || m_editorNavigation != navigation)
                {
                    retired = seq::CommandCanceled(seq::CanceledReason::Superseded);
                }
                if (!retired.IsDone())
                {
                    MIDIAPP_LOG_INFO(seq::DescribeForLog(L"song.switch", retired).c_str());
                    return retired;
                }
            }

            auto const stopPlayback = [this]()
            {
                if (m_engine != nullptr)
                {
                    m_engine->Stop();
                    ForgetPlaybackState();
                }
            };

            // Playback stops before a song from a file goes in, and after the old song's state is
            // cleared for a new song or the sample. Both are the order each has always had.
            if (fromFile)
            {
                stopPlayback();

                if (doc.Name.empty())
                {
                    doc.Name = FileStem(path);
                }
            }

            // A new DocumentId, ids for its placements, a clean history and saved state, and a new
            // version (AppDocument::Replace). A file from a newer version is marked, which changes
            // how it's saved.
            auto const before = m_document.Id();
            ReleaseStageControls();
            ReleaseMixerControls();
            StopSongScripts();
            m_document.Replace(std::move(doc), fromFile ? path : std::wstring{}, fromFile && result.FromNewerVersion);

            CompletePendingSave(seq::CommandStale(seq::StaleReason::DocumentChanged));

            // A setlist's tempo is for the song it opened (MainWindowSetlist.cpp), which sets it after this.
            m_setlistTempo = 0;
            ForgetLiveControls();
            ForgetStateRecalls();

            // A new song's first track plays to the synth once it's found. A song from a file keeps
            // the destinations it has.
            m_wantsDefaultDestination = !fromFile;

            // Nothing from the old song stays selected, the Ctrl selection and the launcher's slot
            // included (AppSelection::Clear). A mixer change that wasn't kept is dropped, not applied
            // to the new song.
            m_selection.Clear();
            m_selectionBeforeEdit.reset();
            m_automationArmed.clear();
            m_mixerTrackIds.clear();

            // Tracks the old song's import left waiting for the synth aren't in this one.
            m_awaitingSynth.clear();

            if (!fromFile)
            {
                stopPlayback();
            }

            m_position = 0;
            m_scrollX = 0;
            m_scrollY = 0;

            auto const failed = m_songReplaced.Raise(seq::SongReplaced{ before, m_document.Id(), source });

            if (failed > 0)
            {
                MIDIAPP_LOG_WARNING((L"song.switch: " + std::to_wstring(failed) + L" listener(s) failed").c_str());
            }

            // A song that opens with two event lanes sending one message from a track plays them
            // both, and says so unless something more important needs the message.
            auto const collisions = TakeNewEventCollisions(true);

            if (fromFile)
            {
                if (m_readOnly)
                {
                    ShowMessage(res::GetString(L"OpenedNewerVersion"));
                }
                else if (result.JsonChangedOutside)
                {
                    ShowMessage(res::GetString(L"SequencePackJsonChanged"));
                }
                else if (result.SkippedItems > 0)
                {
                    ShowMessage(res::FormatString(L"OpenedWithSkippedFormat", result.SkippedItems));
                }
                else
                {
                    ShowEventCollisions(collisions);
                }

                try
                {
                    seq::AppSettings::Current().LastFolder(std::filesystem::path{ path }.parent_path().wstring());
                }
                catch (...)
                {
                }

                RememberRecentSequence(path);
            }

            if (failed > 0)
            {
                auto failure = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"song replaced, but a view could not refresh");
                ShowMessage(res::GetString(failure.MessageKey));
                return failure;
            }

            return seq::CommandDoneWithAdditions({}, {}, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to replace the song.")

        try
        {
            return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"song.switch threw");
        }
        catch (...)
        {
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }

    bool MainWindow::CanReplaceDocument() const noexcept
    {
        // A mixer change that hasn't been kept yet is still a change.
        return m_path.empty() && !m_dirty && m_mixerEdit.What == MixerEdit::Kind::None;
    }

    void MainWindow::OpenFirstClipInEditor() noexcept
    {
        try
        {
            // The first clip on the first track that has one, selected and open in the editor.
            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (track.IsFolder || track.Timeline.empty())
                {
                    return true;
                }

                m_selectedTrackId = track.Id;
                m_selectedPlacement = 0;
                OpenClipInEditor(track.Timeline.front().ClipId, track.Id, track.Timeline.front().RuntimeId);
                return false;
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the first clip.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::OpenInNewWindow(std::wstring const& path, bool sample) noexcept
    {
        try
        {
            std::wstring self(MAX_PATH, L'\0');
            auto const length = ::GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));

            if (length == 0 || length >= self.size())
            {
                LOG_LAST_ERROR();
                ShowMessage(res::GetString(L"CommandFailedNewWindow"));
                return seq::CommandFailed(L"CommandFailedNewWindow", L"Reading the executable path failed.");
            }

            self.resize(length);

            auto const arguments = sample ? std::wstring{ L"--sample" } : path.empty() ? std::wstring{} : L"\"" + path + L"\"";

            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOASYNC;
            info.lpVerb = L"open";
            info.lpFile = self.c_str();
            info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
            info.nShow = SW_SHOWNORMAL;

            if (!::ShellExecuteExW(&info))
            {
                LOG_LAST_ERROR();
                ShowMessage(res::GetString(L"CommandFailedNewWindow"));
                return seq::CommandFailed(L"CommandFailedNewWindow", L"ShellExecuteExW failed.");
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open another window.")
        return seq::CommandFailed(L"CommandFailedNewWindow", L"Opening another window threw.");
    }

    // Open, recent files and drops may start another window. File activation already has its window.
    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OpenChosenSequenceAsync(std::wstring path, seq::CommandCompletion complete)
    {
        return OpenFileAsync(std::move(path), std::move(complete), true);
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::ConfirmPackRecoveryAsync(xaml::XamlRoot root, std::wstring name)
    {
        auto strong = get_strong();
        if (m_closing || !root) { co_return false; }
        controls::ContentDialog dialog;
        dialog.XamlRoot(root);
        dialog.Title(winrt::box_value(res::FormatString(L"SequencePackRecoverTitle", name)));
        dialog.Content(winrt::box_value(res::GetString(L"SequencePackRecoverBody")));
        dialog.PrimaryButtonText(res::GetString(L"SequencePackRecoverOpen"));
        dialog.CloseButtonText(res::GetString(L"DialogCancel"));
        dialog.DefaultButton(controls::ContentDialogButton::Close);
        auto host = root.Content().as<xaml::FrameworkElement>();
        auto unloaded = host.Unloaded(winrt::auto_revoke, [weak = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
        {
            try { if (auto shown = weak.get()) { shown.Hide(); } }
            CATCH_LOG()
        });
        auto answer = co_await dialog.ShowAsync();
        co_return !m_closing && host.IsLoaded() && answer == controls::ContentDialogResult::Primary;
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OpenFileAsync(std::wstring path, seq::CommandCompletion complete, bool chosen)
    {
        auto strong = get_strong();

        try
        {
            auto const extension = std::filesystem::path{ path }.extension().wstring();

            if (_wcsicmp(extension.c_str(), L".midisequence") != 0)
            {
                // A MIDI file from Explorer: a new sequence made from it.
                auto prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    complete(std::move(prepared));
                    co_return;
                }

                if (chosen && !CanReplaceDocument()) { complete(OpenInNewWindow(path)); }
                else { ImportFile(path, complete); }
                co_return;
            }

            // A sequence file is read before the song that's open is touched: pending edits are
            // finished only after the read says the file can replace it (below), so a file from a
            // newer version changes nothing.
            seq::Sequence doc{};
            seq::SequenceReadResult result{};
            bool parsed{ false };

            // Taken before the read, so that when it's done this open can tell whether it may
            // still replace the song (SongSwitch.h).
            auto const ticket = m_songOpens.Start(m_document.Id());

            // Read and parsed away from the window, because a sequence file can be large
            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                auto const read = seq::ReadSequenceFile(path, MaximumSequenceFileBytes, doc);

                if (read.has_value())
                {
                    result = *read;
                    parsed = true;
                }
            });

            // The window may have closed while the file was read.
            if (m_closing)
            {
                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"file.open", seq::CommandCanceled(seq::CanceledReason::Closing)).c_str());
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            // A file that couldn't be read, or a parse that threw, leaves a result that looks like
            // a success, so it's checked apart
            if (!parsed)
            {
                ShowMessage(res::FormatString(L"OpenFailedFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The sequence could not be read or parsed."));
                co_return;
            }

            if (result.Status == seq::SequenceReadStatus::NeedsPackRecovery)
            {
                auto check = m_songOpens.Check(ticket, m_document.Id(), true);
                if (!check.IsDone()) { complete(check); co_return; }
                if (chosen && !CanReplaceDocument()) { complete(OpenInNewWindow(path)); co_return; }
                if (!co_await ConfirmPackRecoveryAsync(RootGrid().XamlRoot(), FileStem(path)))
                {
                    complete(seq::CommandCanceled(m_closing ? seq::CanceledReason::Closing : seq::CanceledReason::Person));
                    co_return;
                }
                check = m_songOpens.Check(ticket, m_document.Id(), true);
                if (!check.IsDone()) { complete(check); co_return; }
                co_await seq::RunOnBackgroundAsync([&] { result = seq::RecoverSequencePack(result, doc); });
                if (m_closing) { complete(seq::CommandCanceled(seq::CanceledReason::Closing)); co_return; }
                check = m_songOpens.Check(ticket, m_document.Id(), true);
                if (!check.IsDone()) { complete(check); co_return; }
            }

            // Another open may have started, another song may be open, or this one may have been
            // changed while the file was read. Its edits are kept rather than lost. Nothing waits
            // between this check and the switch. A file that isn't a sequence changes nothing, so
            // SwitchSong says so as it always has.
            auto check = result.Succeeded() ? m_songOpens.Check(ticket, m_document.Id(), true) : seq::CommandDone();
            if (result.Succeeded() && check.IsDone())
            {
                check = PrepareSongTransition();
                if (check.IsDone())
                {
                    if (chosen && !CanReplaceDocument() && m_songOpens.Check(ticket, m_document.Id(), true).IsDone())
                    {
                        complete(OpenInNewWindow(path));
                        co_return;
                    }
                    check = m_songOpens.Check(ticket, m_document.Id(), CanReplaceDocument());
                }
            }

            if (!check.IsDone())
            {
                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"file.open", check).c_str());

                // A newer open replaces the song instead, so there's nothing to say.
                if (check.Status == seq::CommandStatus::Stale)
                {
                    ShowMessage(res::GetString(check.MessageKey));
                }

                complete(check);
                co_return;
            }

            complete(SwitchSong(seq::SongSource::File, std::move(doc), path, result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a sequence file.")
        complete(seq::CommandFailed(L"CommandFailedOpen", L"Opening the sequence threw."));
    }

    // ---------------------------------------------------------------- import

    // Read and converted away from the window, because a Standard MIDI File can be large.
    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ImportStandardMidiFileAsync(std::wstring path, seq::CommandCompletion complete)
    {
        auto strong = get_strong();

        try
        {
            auto const song = m_document.Id();
            auto const fileName = std::filesystem::path{ path }.filename().wstring();
            seq::ImportedStandardMidiFile imported{};
            bool read{ false };

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                midifile::MidiSequence file{};

                if (!midifile::ReadStandardMidiFile(path, file).Succeeded())
                {
                    return;
                }

                imported = seq::ImportStandardMidiFile(file, fileName);
                read = true;
            });

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            if (!read)
            {
                ShowMessage(res::FormatString(L"ImportFailedFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The Standard MIDI File could not be read."));
                co_return;
            }

            BoundImportedTiming(imported.Tempo, imported.Meter);

            if (imported.Tracks.empty())
            {
                ShowMessage(res::FormatString(L"ImportNothingFormat", FileStem(path)));
                complete(seq::CommandNotAvailable(L"CommandNotAvailableNothingToImport"));
                co_return;
            }

            // It goes in the song it was asked for, which may not be open any more.
            seq::CommandResult applicable{};
            if (!StillApplies(L"file.importStandardMidiFile", seq::EditPreconditions{ .Document = song }, &applicable))
            {
                complete(std::move(applicable));
                co_return;
            }

            auto prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                complete(std::move(prepared));
                co_return;
            }

            seq::ChangeList changes{};

            auto const tracksBefore = TracksBeforeEdit();
            auto const objectsBefore = seq::CaptureCommandObjectIds(m_doc);

            if (IsDefaultTempo(m_doc) && m_doc.Tags.empty())
            {
                if (!imported.Tempo.empty())
                {
                    changes.push_back(seq::MakeTempoChange(m_doc.Tempo, imported.Tempo));
                    m_doc.Tempo = imported.Tempo;
                }

                if (!imported.Meter.empty())
                {
                    changes.push_back(seq::MakeMeterChange(m_doc.Meter, imported.Meter));
                    m_doc.Meter = imported.Meter;
                }
            }

            if (!imported.Tags.empty())
            {
                auto tags = m_doc.Tags;
                tags.insert(tags.end(), imported.Tags.begin(), imported.Tags.end());
                std::stable_sort(tags.begin(), tags.end(), [](seq::Tag const& a, seq::Tag const& b) { return a.Tick < b.Tick; });
                changes.push_back(seq::MakeSequenceTagsChange(m_doc.Tags, tags));
                m_doc.Tags = std::move(tags);
            }

            // A brand new sequence whose only track is the untouched starting one gives way to the file.
            auto const replaceStarter = CanReplaceDocument();

            if (replaceStarter)
            {
                m_doc.Tracks.clear();
                auto removed = seq::RemoveUnusedClips(m_doc);

                for (auto& clip : removed)
                {
                    changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
                }

                if (m_doc.Name.empty())
                {
                    m_doc.Name = imported.Title.empty() ? FileStem(path) : imported.Title;
                }

                if (m_doc.Copyright.empty())
                {
                    m_doc.Copyright = midiapp::SanitizeProvenanceText(imported.Copyright, midiapp::MaximumProvenanceNameLength);
                }
            }

            // Each clip keeps the file's copyright notice with its name (design section 13).
            auto const fileCopyright = midiapp::SanitizeProvenanceText(imported.Copyright, midiapp::MaximumProvenanceNameLength);

            auto const& swatches = seq::TrackColorSwatches();
            size_t colorIndex{ seq::CountTracks(m_doc) };

            for (auto& track : imported.Tracks)
            {
                track.Slots.resize(m_doc.Scenes.size());
                track.Color = swatches[colorIndex++ % swatches.size()];

                // Each track plays to the synth until it's given a device; the file names none.
                PlayOnSynth(track);

                m_doc.Tracks.push_back(std::move(track));
            }

            for (auto& clip : imported.Clips)
            {
                if (!fileCopyright.empty())
                {
                    clip.OriginDetail = std::wstring{ res::FormatString(L"ImportedWithCopyrightFormat", clip.OriginDetail, fileCopyright) };
                }

                seq::SortClip(clip);
                changes.push_back(seq::MakeClipPresenceChange(clip, true));
                m_doc.Clips.push_back(std::move(clip));
            }

            // A sequence has one lyrics track, so a file's lyrics come in only when it has none.
            auto const lyricsLeftOut = imported.Lyrics.has_value() && m_doc.Lyrics.has_value();
            auto const otherWords = imported.Lyrics && !m_doc.Lyrics ? imported.Lyrics->Streams.size() : 0;

            if (imported.Lyrics && !m_doc.Lyrics)
            {
                changes.push_back(seq::MakeLyricsChange(std::nullopt, imported.Lyrics));
                m_doc.Lyrics = std::move(imported.Lyrics);
            }

            // The file's key signatures go on the Key and chords row when it has no keys yet.
            if (imported.Harmony && !imported.Harmony->Keys.empty() && (!m_doc.Harmony || m_doc.Harmony->Keys.empty()))
            {
                auto after = m_doc.Harmony.value_or(seq::HarmonyTrack{});
                after.Keys = imported.Harmony->Keys;
                changes.push_back(seq::MakeHarmonyChange(m_doc.Harmony, after));
                m_doc.Harmony = std::move(after);
            }

            changes.push_back(TracksChange(tracksBefore));

            if (!Commit(std::wstring{ res::GetString(L"UndoImport") }, std::move(changes)))
            {
                complete(seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The imported tracks were refused."));
                co_return;
            }

            auto message = res::FormatString(L"ImportedFormat", FileStem(path), imported.Tracks.size());

            if (lyricsLeftOut)
            {
                message = message + L" " + res::GetString(L"ImportLyricsLeftOut");
            }

            if (otherWords > 0)
            {
                message = message + L" " + res::FormatString(L"ImportLyricStreamsFormat", otherWords);
            }

            if (!lyricsLeftOut && imported.LyricTracksLeftOut > 0)
            {
                message = message + L" " + res::FormatString(L"ImportLyricTracksLeftOutFormat", imported.LyricTracksLeftOut);
            }

            ShowMessage(message);
            PrepareConnectionsAsync();
            complete(seq::CommandDoneWithAdditions(std::wstring{ res::GetString(L"UndoImport") }, objectsBefore, m_doc));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to import a Standard MIDI File.")
        complete(seq::CommandFailed(L"CommandFailedOpen", L"Importing the Standard MIDI File threw."));
    }

    // Read and converted away from the window, the same as a Standard MIDI File.
    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ImportClipFileAsync(std::wstring path, seq::CommandCompletion complete)
    {
        auto strong = get_strong();

        try
        {
            auto const song = m_document.Id();
            seq::ImportedClipFile imported{};
            bool read{ false };

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                auto bytes = midiapp::ReadFileBytes(path, MaximumClipFileBytes);

                if (!bytes.Succeeded())
                {
                    return;
                }

                seq::ClipFile file{};

                if (!seq::ReadClipFile(bytes.Bytes, file).Succeeded())
                {
                    return;
                }

                imported = seq::ImportClipFile(file);
                read = true;
            });

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            if (!read)
            {
                ShowMessage(res::FormatString(L"ImportFailedFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The clip file could not be read."));
                co_return;
            }

            BoundImportedTiming(imported.Tempo, imported.Meter);

            // It goes in the song it was asked for, which may not be open any more.
            seq::CommandResult applicable{};
            if (!StillApplies(L"file.importClipFile", seq::EditPreconditions{ .Document = song }, &applicable))
            {
                complete(std::move(applicable));
                co_return;
            }

            seq::ChangeList changes{};
            auto const tracksBefore = TracksBeforeEdit();
            auto const objectsBefore = seq::CaptureCommandObjectIds(m_doc);

            if (IsDefaultTempo(m_doc))
            {
                if (!imported.Tempo.empty())
                {
                    changes.push_back(seq::MakeTempoChange(m_doc.Tempo, imported.Tempo));
                    m_doc.Tempo = imported.Tempo;
                }

                if (!imported.Meter.empty())
                {
                    changes.push_back(seq::MakeMeterChange(m_doc.Meter, imported.Meter));
                    m_doc.Meter = imported.Meter;
                }
            }

            auto clip = std::move(imported.Content);
            clip.Id = seq::NewId(L"c");
            clip.Name = imported.Name.empty() ? FileStem(path) : imported.Name;
            clip.Origin = seq::ClipOrigin::Imported;
            clip.OriginDetail = std::filesystem::path{ path }.filename().wstring();
            seq::SortClip(clip);

            // The clip's lyrics always come out of its messages, so they never play beside the
            // Lyrics row's. They become the sequence's lyrics track when it has none, so they show
            // and can be edited. A sequence has one lyrics track, so otherwise they're left out,
            // the same as a Standard MIDI File's.
            auto lyrics = seq::TakeLyricsFromClip(clip, seq::SequenceLimits{});
            auto const lyricsLeftOut = lyrics.has_value() && m_doc.Lyrics.has_value();

            if (lyricsLeftOut)
            {
                lyrics.reset();
            }

            auto track = seq::MakeTrack(m_doc, clip.Name, false);
            track.Startup = imported.Startup;
            track.Slots.resize(m_doc.Scenes.size());
            track.Timeline.push_back(seq::Placement{ clip.Id, 0, 0 });
            PlayOnSynth(track);

            if (lyrics)
            {
                lyrics->TrackId = track.Id;
                changes.push_back(seq::MakeLyricsChange(std::nullopt, lyrics));
                m_doc.Lyrics = std::move(lyrics);
            }

            m_doc.Tracks.push_back(std::move(track));
            changes.push_back(seq::MakeClipPresenceChange(clip, true));
            m_doc.Clips.push_back(std::move(clip));
            changes.push_back(TracksChange(tracksBefore));

            if (!Commit(std::wstring{ res::GetString(L"UndoImport") }, std::move(changes)))
            {
                complete(seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The imported clip was refused."));
                co_return;
            }

            auto message = res::FormatString(L"ImportedFormat", FileStem(path), 1);

            if (lyricsLeftOut)
            {
                message = message + L" " + res::GetString(L"ImportLyricsLeftOut");
            }

            ShowMessage(message);
            PrepareConnectionsAsync();
            complete(seq::CommandDoneWithAdditions(std::wstring{ res::GetString(L"UndoImport") }, objectsBefore, m_doc));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to import a MIDI 2.0 clip file.")
        complete(seq::CommandFailed(L"CommandFailedOpen", L"Importing the clip file threw."));
    }

    _Use_decl_annotations_
    void MainWindow::RunFileCommand(seq::ApplicationCommandRequest request, seq::CommandCompletion complete) noexcept
    {
        try
        {
            auto path = request.Arguments.Path.value_or(std::wstring{});
            if (!request.Arguments.Path)
            {
                // A song with more than one set of words asks which to write first.
                using Operation = seq::ApplicationCommand;
                if ((request.Operation == Operation::ExportStandardMidiFile || request.Operation == Operation::ExportLyrics ||
                    request.Operation == Operation::ExportMusicXml) && m_doc.Lyrics && !m_doc.Lyrics->Streams.empty())
                {
                    ExportWithLyricChoiceAsync(request, complete);
                    return;
                }
            }
            if (!request.Arguments.Path)
            {
                auto const name = SafeFileName(m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name);
                using Operation = seq::ApplicationCommand;
                switch (request.Operation)
                {
                case Operation::ImportStandardMidiFile:
                    path = ShowFileDialog(false, {}, { { std::wstring{ res::GetString(L"FileTypeStandardMidiFile") }, L"*.mid;*.midi;*.kar;*.rmi;*.smf" } });
                    break;
                case Operation::ImportClipFile:
                    path = ShowFileDialog(false, {}, { { std::wstring{ res::GetString(L"FileTypeClipFile") }, L"*.midi2" } });
                    break;
                case Operation::ImportDawProject:
                    path = ShowFileDialog(false, {}, { { std::wstring{ res::GetString(L"FileTypeDawProject") }, L"*.dawproject" } });
                    break;
                case Operation::ImportMusicXml:
                    path = ShowFileDialog(false, {}, { { std::wstring{ res::GetString(L"FileTypeMusicXml") }, L"*.musicxml;*.mxl;*.xml" } });
                    break;
                case Operation::ImportCapture:
                    path = ShowFileDialog(false, {}, { { std::wstring{ res::GetString(L"FileTypeCapture") }, L"*.csv" } });
                    break;
                case Operation::ExportStandardMidiFile:
                    path = ShowFileDialog(true, name + L".mid", { { std::wstring{ res::GetString(L"FileTypeStandardMidiFile") }, L"*.mid" } });
                    break;
                case Operation::ExportClipFiles:
                    path = ShowFileDialog(false, {}, {}, true);
                    break;
                case Operation::ExportDawProject:
                    path = ShowFileDialog(true, name + L".dawproject", { { std::wstring{ res::GetString(L"FileTypeDawProject") }, L"*.dawproject" } });
                    break;
                case Operation::ExportMusicXml:
                    path = ShowFileDialog(true, name + L".musicxml", { { std::wstring{ res::GetString(L"FileTypeMusicXml") }, L"*.musicxml" } });
                    break;
                case Operation::ExportLyrics:
                    path = ShowFileDialog(true, name + L".lrc", { { std::wstring{ res::GetString(L"FileTypeLyrics") }, L"*.lrc" } });
                    break;
                default:
                    complete(seq::CommandNotAvailable(seq::CommandUnknownMessageKey));
                    return;
                }
            }

            if (path.empty())
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Person));
                return;
            }
            if (m_closing || request.Context.Document != m_document.Id())
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandStale(seq::StaleReason::DocumentChanged));
                return;
            }

            using Operation = seq::ApplicationCommand;
            switch (request.Operation)
            {
            case Operation::ImportStandardMidiFile: ImportStandardMidiFileAsync(std::move(path), complete); return;
            case Operation::ImportClipFile: ImportClipFileAsync(std::move(path), complete); return;
            case Operation::ImportDawProject: ImportDawProjectAsync(std::move(path), complete); return;
            case Operation::ImportMusicXml: ImportMusicXmlAsync(std::move(path), complete); return;
            case Operation::ImportCapture: ImportCaptureAsync(std::move(path), complete); return;
            case Operation::ExportStandardMidiFile: complete(ExportStandardMidiFile(path, request.Context)); return;
            case Operation::ExportClipFiles: complete(ExportClipFiles(path, request.Context)); return;
            case Operation::ExportDawProject: complete(ExportDawProject(path, request.Context)); return;
            case Operation::ExportMusicXml: ExportMusicXmlAsync(std::move(path), request.Context, complete); return;
            case Operation::ExportLyrics: complete(ExportLyrics(path, request.Context)); return;
            default: complete(seq::CommandNotAvailable(seq::CommandUnknownMessageKey)); return;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run the file command.")
        complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The file command threw."));
    }

    // ---------------------------------------------------------------- export

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ExportStandardMidiFile(std::wstring const& path, seq::CommandContext const& context, size_t lyricStream) noexcept
    {
        try
        {
            auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                { .Document = context.Document, .Version = context.DocumentVersion });
            if (stale != seq::StaleReason::None)
            {
                return seq::CommandStale(stale);
            }

            if (m_doc.Lyrics && lyricStream >= seq::LyricStreamCount(*m_doc.Lyrics))
            {
                lyricStream = 0;
            }

            seq::ClipFileText text{};
            text.SequenceName = m_doc.Name;
            text.Copyright = m_doc.Copyright;

            if (m_doc.Provenance.has_value())
            {
                text.Composer = m_doc.Provenance->Author;
            }

            auto const exported = seq::ExportStandardMidiFile(m_doc, {}, text, lyricStream);

            if (!exported.Succeeded || !midiapp::WriteFileBytes(path, exported.Bytes.data(), exported.Bytes.size()).Succeeded())
            {
                ShowMessage(res::FormatString(L"ExportFailedFormat", FileStem(path)));
                return seq::CommandFailed(L"CommandFailedExport", L"The Standard MIDI file could not be exported.");
            }

            std::wstring message{ exported.SkippedMessages > 0 ?
                res::FormatString(L"ExportedSkippedFormat", FileStem(path), exported.SkippedMessages) :
                res::FormatString(L"ExportedFormat", FileStem(path)) };

            if (auto const leftOut = LyricStreamsLeftOutText(lyricStream); !leftOut.empty())
            {
                message += L' ';
                message += leftOut;
            }

            ShowMessage(winrt::hstring{ message });
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to export a Standard MIDI File.")
        return seq::CommandFailed(L"CommandFailedExport", L"Exporting the Standard MIDI file threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ExportClipFiles(std::wstring const& folder, seq::CommandContext const& context) noexcept
    {
        try
        {
            auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                { .Document = context.Document, .Version = context.DocumentVersion });
            if (stale != seq::StaleReason::None)
            {
                return seq::CommandStale(stale);
            }

            seq::ClipFileText text{};
            text.SequenceName = m_doc.Name;
            text.Copyright = m_doc.Copyright;

            if (m_doc.Provenance.has_value())
            {
                text.Composer = m_doc.Provenance->Author;
            }

            auto const stem = SafeFileName(m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name);
            size_t written{ 0 };
            size_t failed{ 0 };

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (track.IsFolder || track.Timeline.empty())
                {
                    return true;
                }

                auto const clip = seq::ExportTrackToClipFile(m_doc, track, text);
                auto const bytes = seq::WriteClipFile(clip);
                auto const path = (std::filesystem::path{ folder } / (stem + L" - " + SafeFileName(track.Name) + L".midi2")).wstring();

                if (midiapp::WriteFileBytes(path, bytes.data(), bytes.size()).Succeeded())
                {
                    ++written;
                }
                else
                {
                    ++failed;
                }

                return true;
            });

            if (failed > 0)
            {
                ShowMessage(res::FormatString(L"ExportClipFilesFailedFormat", failed));
                return seq::CommandFailed(L"CommandFailedExport", L"One or more MIDI 2.0 clip files could not be written.");
            }
            else
            {
                ShowMessage(res::FormatString(L"ExportedClipFilesFormat", written));
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to export MIDI 2.0 clip files.")
        return seq::CommandFailed(L"CommandFailedExport", L"Exporting the MIDI 2.0 clip files threw.");
    }

    // ---------------------------------------------------------------- save

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SaveAsync(bool chooseName, seq::CommandCompletion complete, seq::DocumentId document)
    {
        auto strong = get_strong();
        auto const savingForClose = m_closeConfirmed;
        auto observesClose = false;

        try
        {
            if (savingForClose)
            {
                auto const original = complete;
                complete = seq::CommandCompletion{ [weak = get_weak(), original](seq::CommandResult result) noexcept
                {
                    try
                    {
                        if (!result.IsDone())
                        {
                            if (auto window = weak.get()) { window->CompleteWindowCloseRequest(result); }
                        }
                        original(std::move(result));
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        auto failure = seq::CommandFailed(L"CommandFailedSave", L"Completing the close-driven save threw.");
                        if (auto window = weak.get()) { window->CompleteWindowCloseRequest(failure); }
                        original(std::move(failure));
                    }
                } };
                observesClose = true;
            }

            if (document == seq::NoDocument)
            {
                document = m_document.Id();
            }
            if (m_closing || document != m_document.Id())
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandStale(seq::StaleReason::DocumentChanged));
                co_return;
            }

            // One save at a time: this one runs when the one writing now is done.
            if (m_saving)
            {
                m_savePending = std::max<uint8_t>(m_savePending, chooseName ? uint8_t{ 2 } : uint8_t{ 1 });
                m_pendingSaveDocument = document;
                if (complete)
                {
                    auto superseded = std::exchange(m_pendingSaveCompletion, std::move(complete));
                    superseded(seq::CommandCanceled(seq::CanceledReason::Superseded));
                }
                co_return;
            }

            auto prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                complete(std::move(prepared));
                co_return;
            }

            // Set before the file dialog, which runs the window's timers while it's open, so an
            // autosave can't write the same file while this one is choosing where to write.
            m_saving = true;
            auto writing = wil::scope_exit([this]() noexcept { m_saving = false; });

            // Words still being typed go on the history before they go in the file.
            FlushGeneratorText();

            auto path = m_path;

            // A file from a newer version is never saved over: its settings this version doesn't
            // know about would be lost. A copy can be saved (AppDocument::SaveAsksForName).
            if (m_document.SaveAsksForName(chooseName))
            {
                auto const name = SafeFileName(m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name);

                path = ShowFileDialog(true, name + L".midisequence", {
                    { std::wstring{ res::GetString(L"FileTypeSequence") }, L"*.midisequence" } });

                if (m_closing || document != m_document.Id())
                {
                    writing.reset();
                    complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandStale(seq::StaleReason::DocumentChanged));
                    RunPendingSave();
                    co_return;
                }

                if (path.empty())
                {
                    m_closeConfirmed = false;

                    // Whatever waited for this one, and an autosave it held off, can go now.
                    writing.reset();

                    if (m_dirty && m_autosaveTimer != nullptr)
                    {
                        m_autosaveTimer.Stop();
                        m_autosaveTimer.Start();
                    }

                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    RunPendingSave();
                    CloseIfAsked();
                    co_return;
                }

                prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    writing.reset();
                    complete(std::move(prepared));
                    RunPendingSave();
                    co_return;
                }
                FlushGeneratorText();
            }

            if (m_doc.Name.empty())
            {
                m_doc.Name = FileStem(path);
            }

            // Saved for the first time, it says who made it and how (design section 13).
            StampProvenance();

            // What's written is this version: edits made while it writes still need saving.
            auto const version = m_version;
            auto const snapshot = seq::SnapshotSequenceFile(m_doc);
            auto const protectedOriginal = m_readOnly ? m_path : std::wstring{};
            bool saved{ false };
            bool converted{};
            co_await ::midisequencer::RunOnBackgroundAsync([&]() { saved = seq::SaveSequenceFile(path, snapshot, converted, protectedOriginal); });
            writing.reset();

            // The captured song may have been written, but its completion must never change
            // the path or saved state of a replacement song.
            if (m_closing || document != m_document.Id())
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    savingForClose ? seq::CommandStale(seq::StaleReason::DocumentChanged) :
                    saved ? seq::CommandDone() : seq::CommandFailed(L"CommandFailedSave", L"Writing the previous song failed."));
                RunPendingSave();
                co_return;
            }

            if (!saved)
            {
                // Closing asks next time, rather than trying the same file again. An ordinary save
                // that fails leaves an earlier close's failure as it was.
                m_closeSaveFailed = m_closeSaveFailed || m_closeConfirmed;
                m_closeConfirmed = false;
                ShowMessage(res::FormatString(!protectedOriginal.empty() && seq::SameSequencePath(path, protectedOriginal) ?
                    L"SequenceSaveNewerOriginal" : L"SaveFailedFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedSave", L"Writing the sequence file failed."));
                RunPendingSave();
                CloseIfAsked();
                co_return;
            }

            // A floating pane can acquire a draft during the write without changing the version.
            if (converted) { ShowMessage(res::GetString(L"SequencePackConverted")); }
            prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                if (!observesClose) { CompleteWindowCloseRequest(prepared); }
                complete(std::move(prepared));
                RunPendingSave();
                co_return;
            }

            m_path = path;
            m_dirty = version != m_version;
            m_readOnly = false;
            m_closeSaveFailed = false;
            m_savedAt = std::chrono::system_clock::now();
            m_autosaved = false;

            UpdateTitle();
            UpdateSavedState();

            try
            {
                seq::AppSettings::Current().LastFolder(std::filesystem::path{ path }.parent_path().wstring());
            }
            catch (...)
            {
            }

            RememberRecentSequence(path);
            complete(seq::CommandDone());

            if (m_closeConfirmed)
            {
                // Whatever changed while it wrote is saved too, before the window closes.
                if (m_dirty)
                {
                    SaveAsync(false);
                }
                else
                {
                    CloseApprovedWindow();
                }

                co_return;
            }

            if (m_dirty && m_autosaveTimer != nullptr)
            {
                m_autosaveTimer.Stop();
                m_autosaveTimer.Start();
            }

            RunPendingSave();
            CloseIfAsked();
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the sequence.")
        auto failure = seq::CommandFailed(L"CommandFailedSave", L"Saving the sequence threw.");
        if (savingForClose && !observesClose) { CompleteWindowCloseRequest(failure); }
        complete(std::move(failure));
        RunPendingSave();
        CloseIfAsked();
    }

    _Use_decl_annotations_
    void MainWindow::CompletePendingSave(seq::CommandResult result) noexcept
    {
        try
        {
            m_savePending = 0;
            m_pendingSaveDocument = seq::NoDocument;
            auto complete = std::exchange(m_pendingSaveCompletion, {});
            complete(std::move(result));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to complete a save that was waiting.")
    }

    _Use_decl_annotations_
    bool MainWindow::FinishPendingSaveAfterWrite(seq::DocumentId writtenDocument, bool saved) noexcept
    {
        try
        {
            if (m_savePending == 0)
            {
                return true;
            }

            auto result = m_document.PendingSaveResult(
                m_pendingSaveDocument, writtenDocument, saved, m_savePending == 2, m_closing, m_closeRequested);
            if (result)
            {
                auto const done = result->IsDone();
                CompletePendingSave(std::move(*result));
                return done;
            }

            RunPendingSave();
            return false;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a save after a setlist write.")

        CompletePendingSave(seq::CommandFailed(L"CommandFailedSave", L"Completing the pending save threw."));
        return false;
    }

    void MainWindow::RunPendingSave() noexcept
    {
        seq::CommandCompletion complete{};
        try
        {
            if (m_closing)
            {
                CompletePendingSave(seq::CommandCanceled(seq::CanceledReason::Closing));
            }
            else if (m_savePending != 0)
            {
                auto const chooseName = m_savePending == 2;
                m_savePending = 0;
                auto const document = std::exchange(m_pendingSaveDocument, seq::NoDocument);
                complete = std::exchange(m_pendingSaveCompletion, {});
                SaveAsync(chooseName, complete, document);
            }
            return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start a save that was waiting.")
        auto failed = seq::CommandFailed(L"CommandFailedSave", L"Starting the pending save threw.");
        if (complete) { complete(std::move(failed)); }
        else { CompletePendingSave(std::move(failed)); }
    }

    winrt::fire_and_forget MainWindow::AutosaveAsync()
    {
        auto strong = get_strong();

        try
        {
            // Only a sequence that already has a file saves itself, and only when that's on. A new
            // one asks for a name first (AppDocument::SavesByItself).
            if (!m_document.SavesByItself(m_closing, seq::AppSettings::Current().AutoSave()))
            {
                co_return;
            }

            // A save writing now starts the timer again when it's done, if there's more to save.
            if (m_saving)
            {
                co_return;
            }

            // Words still being typed go in the file too.
            auto const finished = TryFinishClipEditorEdits();
            if (!finished.IsDone())
            {
                if (finished.Status == seq::CommandStatus::NotAvailable)
                {
                    if (m_document.AutosaveWaits()) { m_autosaveTimer.Start(); }
                }
                else
                {
                    MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"file.autosave", finished).c_str());
                    ShowMessage(res::GetString(finished.MessageKey));
                }
                co_return;
            }
            FlushGeneratorText();

            auto const path = m_path;
            auto const document = m_document.Id();
            auto const version = m_version;
            auto const snapshot = seq::SnapshotSequenceFile(m_doc);
            bool saved{ false };
            bool converted{};

            m_saving = true;
            auto writing = wil::scope_exit([this]() noexcept { m_saving = false; });
            co_await ::midisequencer::RunOnBackgroundAsync([&]() { saved = seq::SaveSequenceFile(path, snapshot, converted); });
            writing.reset();

            if (!m_closing && document == m_document.Id() && path == m_path)
            {
                if (converted) { ShowMessage(res::GetString(L"SequencePackConverted")); }
                else if (!saved) { ShowMessage(res::FormatString(L"SaveFailedFormat", FileStem(path))); }
            }
            if (saved && !m_closing && document == m_document.Id() && path == m_path)
            {
                // Edits made while it was saving still need saving.
                m_dirty = version != m_version;
                m_savedAt = std::chrono::system_clock::now();
                m_autosaved = true;

                // The file saves again, so closing can save to it rather than ask.
                m_closeSaveFailed = false;
                UpdateTitle();
                UpdateSavedState();

                if (m_dirty)
                {
                    m_autosaveTimer.Start();
                }
            }

            RunPendingSave();
            CloseIfAsked();
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the sequence automatically.")
        RunPendingSave();
        CloseIfAsked();
    }

    void MainWindow::UpdateSavedState() noexcept
    {
        try
        {
            std::wstring_view key{};

            if (m_readOnly)
            {
                key = L"ChipReadOnly";
            }
            else if (m_dirty)
            {
                key = m_path.empty() ? L"ChipNotSaved" : L"ChipSaving";
            }
            else
            {
                key = m_path.empty() ? L"ChipNotSaved" : L"ChipSaved";
            }

            SavedChipText().Text(res::GetString(key));

            auto const saved = !m_dirty && !m_path.empty() && !m_readOnly;

            SavedChipShape().Fill(ThemeBrush(saved ? L"SeqChipOnBrush" : L"SeqChipBrush"));
            SavedChipShape().Stroke(ThemeBrush(saved ? L"SeqChipOnStrokeBrush" : L"SeqStrokeStrongBrush"));

            auto const textBrush = saved ? ThemeBrush(L"SeqPlayBrush") : media::Brush{ BrushFor(m_palette.Text2) };

            if (textBrush != nullptr)
            {
                SavedChipText().Foreground(textBrush);
                SavedChipIcon().Foreground(textBrush);
            }

            SavedChipIcon().Glyph(saved ? L"\uE73E" : m_readOnly ? L"\uE72E" : L"\uE7C3");
            m_transportPlates.Refresh();

            if (m_savedAt.has_value())
            {
                auto const time = std::chrono::system_clock::to_time_t(*m_savedAt);
                SYSTEMTIME local{};
                FILETIME file{};
                ULARGE_INTEGER value{};
                value.QuadPart = (static_cast<uint64_t>(time) + 11644473600ull) * 10000000ull;
                file.dwLowDateTime = value.LowPart;
                file.dwHighDateTime = value.HighPart;
                FILETIME localFile{};
                ::FileTimeToLocalFileTime(&file, &localFile);
                ::FileTimeToSystemTime(&localFile, &local);

                wchar_t clock[64]{};
                ::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, clock, 64);

                SavedStatusText().Text(res::FormatString(m_autosaved ? L"AutosavedAtFormat" : L"SavedAtFormat", std::wstring{ clock }));
            }
            else
            {
                SavedStatusText().Text(L"");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show whether the sequence is saved.")
    }

    // ---------------------------------------------------------------- dialogs

    _Use_decl_annotations_
    std::wstring MainWindow::ShowFileDialog(bool save, std::wstring const& defaultName, std::vector<std::pair<std::wstring, std::wstring>> const& filters, bool folders, std::wstring const& startFolder) noexcept
    {
        try
        {
            std::wstring path{};
            auto const root = Content() ? Content().XamlRoot() : nullptr;
            auto const result = ShowFileDialogInRoot(root, save, defaultName, filters, path, folders, startFolder);
            return result.IsDone() ? path : std::wstring{};
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                auto result = seq::CommandFailed(L"CommandFailedFileDialog", L"The legacy file dialog host could not be read.");
                ReportShellDialogResult(result);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a file dialog host failure.")
        }
        return {};
    }

    _Use_decl_annotations_
    std::wstring MainWindow::DocumentsFolder(std::wstring const& subfolder) noexcept
    {
        try
        {
            wil::unique_cotaskmem_string documents{};

            if (FAILED(::SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents)))
            {
                return {};
            }

            auto folder = std::filesystem::path{ documents.get() } / subfolder;
            std::error_code error{};
            std::filesystem::create_directories(folder, error);

            return folder.wstring();
        }
        catch (...)
        {
            return {};
        }
    }

    // ---------------------------------------------------------------- edits and undo

    _Use_decl_annotations_
    bool MainWindow::Commit(std::wstring const& name, seq::ChangeList changes)
    {
        // A waiting mixer change goes first, but only after this edit passes validation.
        m_undo.Commit(name, std::move(changes), [this]() { RecordMixerEdit(); });

        if (ShowRefusedEdit())
        {
            return false;
        }

        m_selectionBeforeEdit.reset();
        DocumentChanged();
        return true;
    }

    std::vector<seq::Track> MainWindow::TracksBeforeEdit()
    {
        m_selectionBeforeEdit = m_selection.CaptureBeforeEdit(m_document.Id(), m_doc.Tracks);
        m_selectionBeforeEdit->EditorNotes = m_roll.Selection();
        return m_doc.Tracks;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::EditTracks(std::wstring const& name, std::function<void(seq::Sequence&)> const& edit)
    {
        try
        {
            auto before = TracksBeforeEdit();
            edit(m_doc);

            seq::ChangeList changes{};
            changes.push_back(TracksChange(std::move(before)));
            if (!Commit(name, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The track edit was refused.");
            }
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the tracks.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Editing tracks threw.");
    }

    _Use_decl_annotations_
    std::unique_ptr<seq::SequenceChange> MainWindow::TracksChange(std::vector<seq::Track> before)
    {
        // New placements get their ids before the after-state is kept, so undo and redo bring back
        // the same ids. A placement that kept its id, moved or not, isn't touched.
        m_document.AssignNewPlacementIds();

        return seq::MakeTracksChange(std::move(before), m_doc.Tracks);
    }

    bool MainWindow::ShowRefusedEdit() noexcept
    {
        try
        {
            auto refusal = m_document.TakeRefusal();

            if (!refusal)
            {
                return false;
            }

            // The song is already back the way it was (AppDocument::CheckCommit). Nothing went on
            // the history, so it isn't changed and doesn't save.
            auto const result = seq::AppDocument::RefusalResult(*refusal);
            MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"song.edit", result).c_str());
            ShowMessage(res::GetString(result.MessageKey));

            auto const before = std::exchange(m_selectionBeforeEdit, std::nullopt);

            if (before.has_value())
            {
                m_selection.RestoreBeforeEdit(*before, m_document.Id(), m_doc);
            }

            m_renderer.InvalidateCaches();
            RebuildLayout();
            Publish();

            if (before.has_value() && before->Document == m_document.Id() && !m_editorClipId.empty())
            {
                OpenClipInEditor(m_editorClipId, m_editorTrackId);
                m_roll.SetSelection(before->EditorNotes);
                UpdateNoteInspector();
                InvalidateEditor();
            }
            else
            {
                RefreshEditor();
            }

            RefreshMixer();
            UpdateUndoButtons();
            UpdateStatusBar();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a refused edit.")

        return true;
    }

    _Use_decl_annotations_
    bool MainWindow::StillApplies(
        std::wstring_view commandId, seq::EditPreconditions const& preconditions, seq::CommandResult* result) noexcept
    {
        try
        {
            auto const problem = seq::CheckPreconditions(m_doc, m_document.Id(), m_version, preconditions);

            if (problem == seq::StaleReason::None)
            {
                if (result) { *result = seq::CommandDone(); }
                return true;
            }

            auto const stale = seq::CommandStale(problem);
            if (result) { *result = stale; }
            MIDIAPP_LOG_INFO(seq::DescribeForLog(commandId, stale).c_str());
            ShowMessage(res::GetString(stale.MessageKey));
            return false;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check that the work still applies.")

        if (result) { *result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Checking the edit preconditions threw."); }
        return false;
    }

    void MainWindow::DocumentChanged() noexcept
    {
        try
        {
            if (ShowRefusedEdit())
            {
                return;
            }

            m_selectionBeforeEdit.reset();

            m_dirty = true;
            m_wantsDefaultDestination = false;
            ++m_version;
            ReconcileClipEditors();

            // Placements may have moved, so a Ctrl selection's indexes no longer hold.
            m_morePlacements.clear();

            m_renderer.InvalidateCaches();
            RebuildLayout();
            Publish();
            RefreshEditor();
            RefreshMixer();

            // Later, not now: an edit made from one of the inspector's own lists would otherwise
            // replace that list's items while it's still raising its selection event.
            DispatcherQueue().TryEnqueue([weak = get_weak()]()
            {
                if (auto strong = weak.get())
                {
                    strong->RefreshInspector();
                }
            });

            UpdateTitle();
            UpdateSavedState();
            UpdateUndoButtons();
            UpdateStatusBar();

            // An undo, a changed destination or a new placement can make two event lanes send the
            // same message from one track. That's a warning, not a refusal.
            ShowEventCollisions(TakeNewEventCollisions(false));

            // An import or an undo can change the tempo and meter under a stopped playhead.
            UpdateDisplays(m_position);
            UpdateLyricsBar();

            if (m_autosaveTimer != nullptr && m_document.AutosaveWaits())
            {
                m_autosaveTimer.Stop();
                m_autosaveTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a change to the sequence.")
    }

    void MainWindow::Publish() noexcept
    {
        try
        {
            if (m_engine != nullptr)
            {
                m_engine->SetSequence(PlayableSequence());
            }

            UpdateEchoRoutes();
            UpdateLiveControlRoutes();
            PrepareConnectionsAsync();

            // The sequence's live transpose button, which a new or opened sequence sets too.
            UpdateLiveTransposeButton();

            // And its Intensity and Variation (MainWindowIntensity.cpp).
            UpdateIntensityControls();

            // And its performance states (MainWindowPerformanceStates.cpp).
            UpdateStateViews();

            if (!m_closing && m_deviceMastersPanel) { RefreshDeviceMasters(); }

            // And Studio setup's and Clock and sync's pages, which list what it uses.
            CheckSettingsStatePages();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hand the sequence to the engine.")
    }

    bool MainWindow::GestureActive() const noexcept
    {
        return m_laneDrag != LaneDrag::None || m_rulerDragging || m_loopGrab != LoopGrab::None || m_trackDrag.Active ||
            m_clipDrag.Pressed || m_tagDrag.Active || m_rowResize.Active || m_pointDrag.What != PointDrag::Kind::None ||
            m_harmonyDrag.Kind != HarmonyDragKind::None || m_meterDrag.Active ||
            m_ringDrag.Active || m_rangeDrag.Active || m_velocityDrag.Active || m_lifePaint.Active ||
            m_roll.InGesture() || m_pattern.InGesture() || m_clipLanes.InGesture() || ClipEditorPaneGestureActive();
    }

    seq::CommandResult MainWindow::Undo() noexcept
    {
        try
        {
            if (GestureActive() || (m_appearanceSettings && m_appearanceSettings->ColorEditActive()))
            {
                return seq::CommandNotAvailable(seq::GestureMessageKey);
            }

            // Words still being typed, then a mixer change still waiting: the last things done, so
            // the first undone.
            auto finished = TryFinishClipEditorEdits();
            if (!finished.IsDone()) { return finished; }
            FlushGeneratorText();
            // A Studio setup or Clock and sync choice still waiting, or a start or offset still
            // being typed, is kept first, so it's what Undo takes back.
            SettleSettingsStatePages();
            auto const recorded = RecordMixerEdit();

            // Selection follows its placement ids; the editor tabs reconcile in DocumentChanged.
            auto const remembered = m_selection.Remember(m_document.Id(), m_doc);

            // The journal takes back the last edit, in the order edits were made (EditJournal.h).
            seq::SettingsJournalTarget* settings = m_appearanceSettings.get();
            if (m_pageSettings) { settings = m_pageSettings.get(); }
            if (m_shellSettingsJournal) { settings = m_shellSettingsJournal.get(); }
            auto const step = m_document.Journal.Undo(m_doc, settings);

            if (step.ChangedSong())
            {
                m_roll.ClearSelection();
                m_selectedPlacement = SIZE_MAX;
                ClearAutomationSelection();
                ReleaseMixerControls(false);
                DocumentChanged();
                RestoreClipSelection(remembered);
            }
            else
            {
                if (step.Result.Status == seq::CommandStatus::Failed)
                {
                    MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"edit.undo", step.Result).c_str());
                }

                if (recorded)
                {
                    DocumentChanged();
                }
            }
            UpdateUndoButtons();
            return step.Result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to undo.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Undo threw.");
    }

    seq::CommandResult MainWindow::Redo() noexcept
    {
        try
        {
            if (GestureActive() || (m_appearanceSettings && m_appearanceSettings->ColorEditActive()))
            {
                return seq::CommandNotAvailable(seq::GestureMessageKey);
            }

            // Words still being typed, or a mixer change still waiting, are new edits, which leave
            // nothing to redo.
            auto finished = TryFinishClipEditorEdits();
            if (!finished.IsDone()) { return finished; }
            FlushGeneratorText();
            SettleSettingsStatePages();
            auto const recorded = RecordMixerEdit();

            auto const remembered = m_selection.Remember(m_document.Id(), m_doc);

            seq::SettingsJournalTarget* settings = m_appearanceSettings.get();
            if (m_pageSettings) { settings = m_pageSettings.get(); }
            if (m_shellSettingsJournal) { settings = m_shellSettingsJournal.get(); }
            auto const step = m_document.Journal.Redo(m_doc, settings);

            if (step.ChangedSong())
            {
                m_roll.ClearSelection();
                m_selectedPlacement = SIZE_MAX;
                ClearAutomationSelection();
                ReleaseMixerControls(false);
                DocumentChanged();
                RestoreClipSelection(remembered);
            }
            else
            {
                if (step.Result.Status == seq::CommandStatus::Failed)
                {
                    MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"edit.redo", step.Result).c_str());
                }

                if (recorded)
                {
                    DocumentChanged();
                }
            }
            UpdateUndoButtons();
            return step.Result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to redo.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Redo threw.");
    }

    void MainWindow::UpdateUndoButtons() noexcept
    {
        try
        {
            auto const& journal = m_document.Journal;
            auto const blocked = GestureActive() || (m_appearanceSettings && m_appearanceSettings->ColorEditActive());
            UndoButton().IsEnabled(!blocked && journal.CanUndo());
            RedoButton().IsEnabled(!blocked && journal.CanRedo());

            auto const undoName = journal.UndoName();
            auto const redoName = journal.RedoName();

            auto const undoText = undoName.empty() ? res::GetString(L"UndoNothing") : res::FormatString(L"UndoFormat", undoName);
            auto const redoText = redoName.empty() ? res::GetString(L"RedoNothing") : res::FormatString(L"RedoFormat", redoName);

            // A screen reader hears the step's name too, not only "Undo".
            controls::ToolTipService::SetToolTip(UndoButton(), winrt::box_value(undoText));
            controls::ToolTipService::SetToolTip(RedoButton(), winrt::box_value(redoText));
            automation::AutomationProperties::SetHelpText(UndoButton(), undoText);
            automation::AutomationProperties::SetHelpText(RedoButton(), redoText);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the undo buttons.")

        try { if (auto refresh = m_refreshShellMenu) { refresh(); } }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update shell menu command state.")
        if (auto const hints = m_actionHints) { hints->Refresh(); }
    }

    _Use_decl_annotations_
    void MainWindow::OnUndoClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"edit.undo", commandkit::Source::Button);
    }

    _Use_decl_annotations_
    void MainWindow::OnRedoClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"edit.redo", commandkit::Source::Button);
    }
}
