// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DeviceListChoices.h"
#include "MessageTranslation.h"
#include "SequenceRender.h"
#include "StringResources.h"
#include "SettingsView.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // What Capture can reach back for, per armed track.
        constexpr size_t MaximumHeardMessages = 50000;
        constexpr double HeardSeconds = 120.0;

        // A note played this much before a slot take starts still counts as its first beat.
        constexpr int64_t SlotEarlyTicks = seq::TicksPerQuarterNote / 4;

        // How long before a slot take ends its notes go to the engine, so the first time round
        // already has them. More than the look-ahead and any device's offset need.
        constexpr double SlotPublishSeconds = 0.3;

        bool SameEndpoint(std::wstring const& left, std::wstring const& right) noexcept
        {
            try
            {
                return midiapp::EndpointIdsMatch(winrt::hstring{ left }, winrt::hstring{ right });
            }
            catch (...)
            {
                return false;
            }
        }

        seq::RecordFilter FilterFor(seq::TrackSource const& source) noexcept
        {
            seq::RecordFilter filter{};
            filter.Group = source.Group;
            filter.Channels = source.Channels;
            filter.Notes = (source.Record & seq::RecordNotes) != 0;
            filter.Controllers = (source.Record & seq::RecordControllers) != 0;
            filter.PitchBend = (source.Record & seq::RecordPitchBend) != 0;
            filter.Pressure = (source.Record & seq::RecordPressure) != 0;
            filter.Program = (source.Record & seq::RecordProgram) != 0;
            filter.SystemExclusive = source.SystemExclusive;
            return filter;
        }

        // A note-on or note-off, in MIDI 1.0 or 2.0: its group, channel and note, and the note-off
        // that ends it.
        struct EchoNote
        {
            uint32_t Key{ 0 };
            bool On{ false };
            std::array<uint32_t, 2> Off{};
        };

        std::optional<EchoNote> EchoNoteOf(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept
        {
            auto const type = words[0] >> 28;
            auto const status = (words[0] >> 20) & 0x0F;

            if ((type != 0x2 && type != 0x4) || (status != 0x8 && status != 0x9) || (type == 0x4 && wordCount < 2))
            {
                return std::nullopt;
            }

            EchoNote note{};
            note.Key = (words[0] >> 8) & 0x0F0F7F;

            // In MIDI 1.0 a note-on at velocity 0 lets the key go; in MIDI 2.0 it doesn't.
            note.On = status == 0x9 && (type == 0x4 || (words[0] & 0x7F) != 0);

            // The same group, channel and note, at the release velocity a device sends when it
            // has none of its own.
            note.Off[0] = (words[0] & 0xFF0FFF00) | 0x00800000 | (type == 0x2 ? 0x40 : 0x00);
            note.Off[1] = type == 0x4 ? 0x80000000 : 0;
            return note;
        }

        uint8_t OffWordCount(_In_ std::array<uint32_t, 2> const& off) noexcept
        {
            return (off[0] >> 28) == 0x4 ? 2 : 1;
        }

        std::wstring FormatTime(double seconds)
        {
            if (seconds < 0)
            {
                seconds = 0;
            }

            auto const totalMilliseconds = static_cast<int64_t>(seconds * 1000.0 + 0.5);
            auto const minutes = totalMilliseconds / 60000;
            auto const secondsPart = (totalMilliseconds / 1000) % 60;
            auto const milliseconds = totalMilliseconds % 1000;

            return std::format(L"{}:{:02}.{:03}", minutes, secondsPart, milliseconds);
        }

        std::wstring ExecutableFolder()
        {
            std::wstring path(MAX_PATH, L'\0');
            auto const length = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));

            if (length == 0 || length >= path.size())
            {
                return {};
            }

            path.resize(length);
            return std::filesystem::path{ path }.parent_path().wstring();
        }
    }

    // ---------------------------------------------------------------- MIDI

    winrt::fire_and_forget MainWindow::StartMidiAsync()
    {
        auto strong = get_strong();

        try
        {
            midi2::MidiSession session{ nullptr };
            auto available = false;

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                midiapp::EndpointCatalog::Current().Start();

                available = midi2::MidiApi::EnsureServiceAvailable();

                if (available)
                {
                    session = midi2::MidiSession::Create(res::GetString(L"AppDisplayName"));
                }
            });

            if (m_closing)
            {
                if (session != nullptr)
                {
                    session.Close();
                }

                co_return;
            }

            if (!available || session == nullptr)
            {
                ShowMessage(res::GetString(L"MidiUnavailable"));
                UpdateStatusBar();
                co_return;
            }

            m_session = session;
            m_output = std::make_unique<seq::SessionEngineOutput>(m_session);

            auto const directory = m_directory;
            m_output->SetResolver([directory](seq::EndpointRef const& endpoint) { return directory->ResolveId(endpoint); });

            seq::EngineClock clock{};
            clock.Now = []() { return midi2::MidiClock::Now(); };
            clock.TicksPerSecond = midi2::MidiClock::TimestampFrequency();

            m_engine = std::make_unique<seq::PlaybackEngine>(*m_output, clock);
            m_engine->SetDestinationLookup([directory](seq::EndpointRef const& endpoint, uint8_t group) { return directory->Lookup(endpoint, group); });
            m_engine->SetSequence(PlayableSequence());
            m_engine->Locate(m_position);
            ApplyEngineSettings();

            // Record performance turned on before MIDI was ready.
            if (auto const tap = m_performanceTap.load(); tap != nullptr)
            {
                m_engine->SetPerformanceTap(tap);
            }

            m_engine->StartThread();

            m_uiQueue = DispatcherQueue();
            m_sources = std::make_shared<seq::SourceMonitor>(m_session);

            auto weak = get_weak();
            m_sources->SetHandler([weak](std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount)
            {
                if (auto window = weak.get())
                {
                    window->OnSourceMessage(endpointId, timestamp, words, wordCount);
                }
            });

            RefreshEndpoints();
            UpdateTransport();

            if (seq::AppSettings::Current().RemoteControlEnabled())
            {
                StartRemoteControlAsync();
            }

            // A launch or Play pressed while MIDI was starting.
            RunWaitingForMidi();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start MIDI.")
    }

    void MainWindow::RefreshEndpoints() noexcept
    {
        try
        {
            // One at a time. A change that arrives during one may have come after it looked, so
            // it runs once more when it's done.
            if (m_endpointRefreshPending.exchange(true))
            {
                m_endpointRefreshAgain = true;
                return;
            }

            [](winrt::com_ptr<MainWindow> strong) -> winrt::fire_and_forget
            {
                try
                {
                    std::vector<std::wstring> detail{};

                    // The id of the endpoint that's here when there is one, so a device that
                    // moved to another port is still read in full.
                    auto const addDetail = [&strong, &detail](seq::EndpointRef const& endpoint)
                    {
                        if (endpoint.IsEmpty())
                        {
                            return;
                        }

                        auto id = strong->m_directory->ResolveId(endpoint);

                        if (id.empty())
                        {
                            id = endpoint.Id;
                        }

                        if (!id.empty())
                        {
                            detail.push_back(std::move(id));
                        }
                    };

                    seq::ForEachTrack(strong->m_doc, [&](seq::Track const& track, size_t)
                    {
                        if (!track.IsFolder)
                        {
                            addDetail(track.Destination.Endpoint);
                        }

                        return true;
                    });

                    // The devices Studio setup sends the clock and tempo to, and the metronome
                    // and time code, so what each group speaks is known for them too.
                    auto const& settings = seq::AppSettings::Current();

                    for (auto const& output : settings.ClockOutputs())
                    {
                        addDetail(seq::EndpointRef{ output.EndpointName, output.EndpointId });
                    }

                    addDetail(seq::EndpointRef{ settings.MetronomeEndpointName(), settings.MetronomeEndpointId() });
                    addDetail(seq::EndpointRef{ settings.TimeCode().EndpointName, settings.TimeCode().EndpointId });

                    auto const directory = strong->m_directory;
                    co_await ::midisequencer::RunOnBackgroundAsync([&]() { directory->Refresh(detail); });

                    strong->m_endpointRefreshPending = false;

                    if (strong->m_closing)
                    {
                        co_return;
                    }

                    // A new sequence's first track plays to the General MIDI Synth.
                    if (strong->m_wantsDefaultDestination && !strong->m_dirty)
                    {
                        if (auto const synth = directory->Resolve(seq::EndpointRef{ L"", directory->SynthEndpointId() }); synth.has_value())
                        {
                            seq::ForEachTrack(strong->m_doc, [&](seq::Track const& track, size_t)
                            {
                                if (!track.IsFolder && track.Destination.Endpoint.IsEmpty())
                                {
                                    if (auto t = seq::FindTrack(strong->m_doc, track.Id); t != nullptr)
                                    {
                                        t->Destination.Endpoint = seq::EndpointDirectory::MakeRef(synth->Live);
                                    }
                                }

                                return true;
                            });

                            strong->m_wantsDefaultDestination = false;
                            strong->Publish();
                        }
                    }

                    // Tracks an import made before the synth was known get it now.
                    if (!strong->m_awaitingSynth.empty())
                    {
                        if (auto const synth = directory->Resolve(seq::EndpointRef{ L"", directory->SynthEndpointId() }); synth.has_value())
                        {
                            for (auto const& id : strong->m_awaitingSynth)
                            {
                                if (auto track = seq::FindTrack(strong->m_doc, id); track != nullptr && !track->IsFolder && track->Destination.Endpoint.IsEmpty())
                                {
                                    track->Destination.Endpoint = seq::EndpointDirectory::MakeRef(synth->Live);
                                }
                            }

                            strong->m_awaitingSynth.clear();
                            strong->Publish();
                        }
                    }

                    auto const removed = std::erase_if(strong->m_controllerNames, [&directory](auto const& entry)
                    {
                        return directory->ResolveId(seq::EndpointRef{ L"", entry.first.first }).empty();
                    });
                    if (removed != 0) { strong->RefreshControllerNames(); }
                    else { strong->RebuildHeaders(); }
                    strong->RefreshInspector();
                    if (auto const settingsWindow = strong->m_settingsWindow)
                    {
                        settingsWindow->RebuildPages(seq::settingsids::DefaultOutputTab);
                    }
                    strong->CheckSettingsStatePages();
                    strong->UpdateEditorHeader();
                    strong->ForEachClipEditorPane([](auto& pane)
                    {
                        pane.UpdateEditorHeader();
                        if (pane.EditorShowsPattern()) { pane.UpdatePatternFooter(); }
                        else if (pane.EditorShowsGenerator()) { pane.UpdateGeneratorFooter(); }
                    });

                    // A pattern's or a generator's footer says where it plays.
                    if (strong->EditorShowsPattern())
                    {
                        strong->UpdatePatternFooter();
                    }
                    else if (strong->EditorShowsGenerator())
                    {
                        strong->UpdateGeneratorFooter();
                    }

                    strong->UpdateStatusBar();
                    strong->PrepareConnectionsAsync();

                    if (strong->m_endpointRefreshAgain.exchange(false))
                    {
                        strong->RefreshEndpoints();
                    }
                }
                catch (...)
                {
                    strong->m_endpointRefreshPending = false;
                }
            }(get_strong());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the endpoints.")
    }

    winrt::fire_and_forget MainWindow::PrepareConnectionsAsync()
    {
        auto strong = get_strong();

        try
        {
            if (m_output == nullptr || m_sources == nullptr)
            {
                co_return;
            }

            if (m_preparing.exchange(true))
            {
                m_preparePending = true;
                co_return;
            }

            do
            {
                m_preparePending = false;

                // Every destination the sequence plays to, the metronome, and the sources of
                // the armed tracks and of tracks whose arpeggiator plays what's held.
                std::vector<seq::EndpointRef> destinations{};
                std::vector<std::wstring> sources{};

                // The groups each one is used on, so the groups turned off in Studio setup can be
                // left out.
                std::map<std::pair<std::wstring, std::wstring>, uint16_t> sendsTo{};
                std::map<std::wstring, uint16_t> listensTo{};

                auto const sendTo = [&sendsTo](seq::EndpointRef const& endpoint, uint8_t const group)
                {
                    auto& groups = sendsTo[std::make_pair(endpoint.Name, endpoint.Id)];
                    groups = static_cast<uint16_t>(groups | (1u << (group & 0x0F)));
                };

                seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
                {
                    if (!track.IsFolder && !track.Destination.Endpoint.IsEmpty())
                    {
                        if (std::find(destinations.begin(), destinations.end(), track.Destination.Endpoint) == destinations.end())
                        {
                            destinations.push_back(track.Destination.Endpoint);
                        }

                        sendTo(track.Destination.Endpoint, track.Destination.Group);
                    }

                    if (!track.IsFolder && !track.Source.Endpoint.IsEmpty() &&
                        (m_armed.contains(track.Id) || seq::TrackHasHeldKeysArpeggiator(m_doc, track)))
                    {
                        auto const id = m_directory->ResolveId(track.Source.Endpoint);

                        if (!id.empty())
                        {
                            sources.push_back(id);

                            auto& groups = listensTo[id];
                            groups = static_cast<uint16_t>(groups | (track.Source.Group >= 0 ? (1u << (track.Source.Group & 0x0F)) : AnySourceGroups(track.Source.Endpoint)));
                        }
                    }

                    return true;
                });

                // What a note field's Listen waits on, and the Chords window's MIDI input, on
                // every group.
                auto listenSources = NoteListenSources();

                for (auto&& id : ChordListenSources())
                {
                    listenSources.push_back(std::move(id));
                }

                for (auto const& id : listenSources)
                {
                    if (std::find(sources.begin(), sources.end(), id) == sources.end())
                    {
                        sources.push_back(id);
                    }

                    listensTo[id] = 0xFFFF;
                }

                // The keyboard whose keys set live transpose, and what Set transpose source's
                // Learn waits on (MainWindowTransposeSource.cpp). Record from off in Studio setup
                // leaves them out, as it does a track's source.
                if (auto const transpose = TransposeSourceInUse(); transpose.IsOn())
                {
                    if (auto const id = m_directory->ResolveId(transpose.Endpoint); !id.empty())
                    {
                        if (std::find(sources.begin(), sources.end(), id) == sources.end())
                        {
                            sources.push_back(id);
                        }

                        auto& groups = listensTo[id];
                        groups = static_cast<uint16_t>(groups | (transpose.Group >= 0 ? (1u << (transpose.Group & 0x0F)) : AnySourceGroups(transpose.Endpoint)));
                    }
                }

                for (auto const& id : TransposeLearnSources())
                {
                    if (std::find(sources.begin(), sources.end(), id) == sources.end())
                    {
                        sources.push_back(id);
                    }

                    listensTo[id] = 0xFFFF;
                }

                // What controller Learn waits on, and the devices whose controllers move generators'
                // settings, on the group each was learned on (MainWindowLiveControls.cpp).
                for (auto const& id : ControllerLearnSources())
                {
                    if (std::find(sources.begin(), sources.end(), id) == sources.end())
                    {
                        sources.push_back(id);
                    }

                    listensTo[id] = 0xFFFF;
                }

                for (auto const& [id, group] : LiveControlSources())
                {
                    if (std::find(sources.begin(), sources.end(), id) == sources.end())
                    {
                        sources.push_back(id);
                    }

                    auto& groups = listensTo[id];
                    groups = static_cast<uint16_t>(groups | (1u << (group & 0x0F)));
                }

                // The Key and chords row's own chords, when Play chords is on (MainWindowHarmony.cpp).
                if (auto const chords = ChordsDestination(); !chords.IsEmpty())
                {
                    if (std::find(destinations.begin(), destinations.end(), chords) == destinations.end())
                    {
                        destinations.push_back(chords);
                    }

                    sendTo(chords, 0);
                }

                auto& settings = seq::AppSettings::Current();

                // The device whose clock the sequence follows. Its messages come in with the
                // sources', and the input thread picks them out by this id.
                {
                    auto const& follow = settings.FollowClock();
                    auto const followId = follow.IsOn() ? m_directory->ResolveId(seq::EndpointRef{ follow.EndpointName, follow.EndpointId }) : std::wstring{};

                    if (!followId.empty() && std::find(sources.begin(), sources.end(), followId) == sources.end())
                    {
                        sources.push_back(followId);
                    }

                    if (!followId.empty())
                    {
                        auto& groups = listensTo[followId];
                        groups = static_cast<uint16_t>(groups | (1u << (follow.Group & 0x0F)));
                    }

                    std::scoped_lock guard{ m_inputLock };
                    m_followSourceId = followId;
                    m_followGroup = follow.Group;
                }

                if (settings.MetronomeEnabled())
                {
                    seq::EndpointRef metronome{ settings.MetronomeEndpointName(), settings.MetronomeEndpointId() };

                    if (metronome.IsEmpty())
                    {
                        metronome.Id = m_directory->SynthEndpointId();
                    }

                    if (!metronome.IsEmpty() && std::find(destinations.begin(), destinations.end(), metronome) == destinations.end())
                    {
                        destinations.push_back(metronome);
                    }

                    if (!metronome.IsEmpty())
                    {
                        sendTo(metronome, settings.MetronomeGroup());
                    }
                }

                // The devices that follow the sequencer's clock, and where time code goes.
                auto const addDestination = [&destinations, &sendTo](seq::EndpointRef const& endpoint, uint8_t const group)
                {
                    if (!endpoint.IsEmpty() && std::find(destinations.begin(), destinations.end(), endpoint) == destinations.end())
                    {
                        destinations.push_back(endpoint);
                    }

                    if (!endpoint.IsEmpty())
                    {
                        sendTo(endpoint, group);
                    }
                };

                for (auto const& clock : settings.ClockOutputs())
                {
                    addDestination(seq::EndpointRef{ clock.EndpointName, clock.EndpointId }, clock.Group);
                }

                if (settings.TimeCode().IsOn())
                {
                    addDestination(seq::EndpointRef{ settings.TimeCode().EndpointName, settings.TimeCode().EndpointId }, settings.TimeCode().Group);
                }

                PrepareInputScripts(sources, listensTo);
                LeaveOutGroupsOff(destinations, sendsTo, sources, listensTo);

                auto* output = m_output.get();
                auto* monitor = m_sources.get();

                co_await ::midisequencer::RunOnBackgroundAsync([&]()
                {
                    output->Prepare(destinations);
                    monitor->Prepare(sources);
                });

                if (m_closing)
                {
                    break;
                }
            } while (m_preparePending.load());

            m_preparing = false;
            UpdateEchoRoutes();
            if (!m_inputScriptFiles.empty() || !m_trackScriptFiles.empty()) { CheckInputScriptsAsync(); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            m_preparing = false;
        }
    }

    seq::CommandResult MainWindow::ApplyEngineSettings() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return seq::CommandDone();
            }

            auto const& settings = seq::AppSettings::Current();

            seq::EngineSettings engine{};
            engine.Metronome.Enabled = settings.MetronomeEnabled() && (!settings.MetronomeOnlyWhileRecording() || m_recording || m_slotRecording);
            engine.Metronome.Endpoint = seq::EndpointRef{ settings.MetronomeEndpointName(), settings.MetronomeEndpointId() };

            if (engine.Metronome.Endpoint.IsEmpty())
            {
                engine.Metronome.Endpoint.Id = m_directory->SynthEndpointId();
            }

            engine.Metronome.Group = settings.MetronomeGroup();
            engine.Metronome.Channel = settings.MetronomeChannel();
            engine.Metronome.Note = settings.MetronomeNote();

            engine.LoopEnabled = LoopToggle().IsChecked().GetBoolean() && m_loopEnd > m_loopStart;
            engine.LoopStart = m_loopStart;
            engine.LoopEnd = m_loopEnd;

            for (auto const& output : settings.ClockOutputs())
            {
                seq::ClockOutput clock{};
                clock.Endpoint = seq::EndpointRef{ output.EndpointName, output.EndpointId };

                // Never to the General MIDI Synth, whatever was saved: it doesn't use it.
                if (IsSynthEndpoint(clock.Endpoint))
                {
                    continue;
                }

                clock.Group = output.Group;
                clock.OffsetMicroseconds = output.OffsetMilliseconds * 1000;
                clock.SendClock = output.Clock;
                clock.SendStartStop = output.StartStop;
                clock.SendSongPosition = output.SongPosition;
                clock.SendTempo = output.Tempo;
                engine.ClockOutputs.push_back(std::move(clock));
            }

            if (auto const& timeCode = settings.TimeCode(); timeCode.IsOn())
            {
                seq::TimeCodeOutput output{};
                output.Endpoint = seq::EndpointRef{ timeCode.EndpointName, timeCode.EndpointId };
                output.Group = timeCode.Group;
                output.Rate = midiapp::FrameRateFromValue(timeCode.Rate);

                if (!midiapp::TryParsePosition(timeCode.Start, output.Rate, output.Start))
                {
                    output.Start = midiapp::MidiTimeCodePosition{};
                }

                engine.TimeCodeOutputs.push_back(std::move(output));
            }

            engine.FollowKeepsPlaying = settings.FollowClock().KeepPlayingWhenLost;

            m_engine->SetSettings(engine);
            m_engine->SetTransposeSettings(settings.TransposeSource().Playing);
            m_engine->SetFollowing(settings.FollowClock().IsOn());
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the playback settings.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Applying the playback settings threw.");
    }

    // ---------------------------------------------------------------- the transport

    _Use_decl_annotations_
    void MainWindow::Play(int64_t fromTick, seq::CommandCompletion complete) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                // MIDI is still starting: it plays from here once it has.
                WaitForMidi([weak = get_weak(), fromTick, document = m_document.Id(), complete]()
                {
                    if (auto strong = weak.get(); strong != nullptr && !strong->m_closing)
                    {
                        if (document == strong->m_document.Id())
                        {
                            strong->Play(fromTick, complete);
                        }
                        else
                        {
                            complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
                        }
                    }
                    else
                    {
                        complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    }
                });
                UpdateTransport();
                return;
            }

            ApplyEngineSettings();

            // Following another device's clock, that device starts playback.
            if (m_engine->IsFollowing())
            {
                auto const& follow = seq::AppSettings::Current().FollowClock();
                ShowMessage(res::FormatString(L"FollowPlayWaitsFormat", follow.EndpointName.empty() ? follow.EndpointId : follow.EndpointName));
                UpdateTransport();
                complete(seq::CommandNotAvailable(L"CommandNotAvailableFollowingClock"));
                return;
            }

            StopChordsPreview();
            m_engine->Play(std::max<int64_t>(0, fromTick));
            m_position = std::max<int64_t>(0, fromTick);

            StartFrames();
            UpdateTransport();
            complete(seq::CommandDone());
            return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play.")
        complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting playback threw."));
    }

    seq::CommandResult MainWindow::Stop() noexcept
    {
        try
        {
            auto recorded = seq::CommandDone();
            if (m_recording)
            {
                recorded = StopRecording();
            }

            FinishSlotRecording(SlotTakeEnd::Stopped);

            if (m_engine == nullptr)
            {
                return recorded;
            }

            if (!m_engine->IsPlaying())
            {
                // Stop when already stopped goes back to the start.
                SetPosition(0);
                ScrollToTick(0);
                return recorded;
            }

            m_position = m_engine->PositionTick();
            m_engine->Stop();

            // An effect a screen reader turned on ends with the music (MainWindowEffects.cpp).
            ReleaseEffects(seq::EffectSource::Latch);

            // Writing from the mixer ends with the music.
            CommitMixerEdit();

            // A controller's moves while playing become one step (MainWindowLiveControls.cpp).
            CommitLiveControlEdit();

            // A performance state picked for the next bar is recalled now (MainWindowPerformanceStates.cpp).
            WatchStateRecalls();

            // What each track will play when playback starts again.
            RefreshLaunchViews();
            UpdateLeds();
            InvalidateEditor();
            return recorded;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Stopping playback threw.");
    }

    void MainWindow::Silence() noexcept
    {
        try
        {
            FinishSlotRecording(SlotTakeEnd::Stopped);

            if (m_engine != nullptr)
            {
                m_engine->Stop();
            }

            // All notes off and sustain off on every channel of every group the sequence plays
            // to, for anything left sounding by something else.
            std::vector<seq::TrackDestination> sent{};

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (track.IsFolder || track.Destination.Endpoint.IsEmpty())
                {
                    return true;
                }

                auto const already = std::find_if(sent.begin(), sent.end(), [&](seq::TrackDestination const& d)
                {
                    return d.Endpoint == track.Destination.Endpoint && d.Group == track.Destination.Group;
                }) != sent.end();

                if (already)
                {
                    return true;
                }

                sent.push_back(track.Destination);

                for (uint8_t channel = 0; channel < 16; ++channel)
                {
                    seq::TrackDestination destination = track.Destination;
                    destination.Channel = static_cast<int8_t>(channel);
                    destination.Protocol = seq::ProtocolChoice::Midi1;

                    for (auto const controller : { 64u, 123u, 120u })
                    {
                        uint32_t const word = 0x20000000u | (static_cast<uint32_t>(track.Destination.Group & 0x0F) << 24) | (0xB0u << 16) | (static_cast<uint32_t>(channel) << 16) | (controller << 8);
                        SendNow(destination, &word, 1);
                    }
                }

                return true;
            });

            RefreshLaunchViews();
            ShowMessage(res::GetString(L"Silenced"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to silence the devices.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetPosition(int64_t tick) noexcept
    {
        try
        {
            m_position = std::max<int64_t>(0, tick);

            if (m_engine != nullptr && m_engine->IsPlaying())
            {
                m_engine->Play(m_position);
            }
            else if (m_engine != nullptr)
            {
                // Stopped, the engine keeps where playback starts next, which launching a clip
                // uses. Without this it starts where playback last stopped, not at the playhead.
                m_engine->Locate(m_position);
            }

            UpdateDisplays(m_position);
            UpdatePlayhead();
            InvalidateArrange();
            InvalidateEditor();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the playhead.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Moving the playhead threw.");
    }

    void MainWindow::UpdateTransport() noexcept
    {
        try
        {
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();

            // A clip launch or an external clock can start playback without going through Play.
            if (playing || m_recording || m_slotTake) { StopChordsPreview(); }

            PlayButton().IsChecked(playing);
            RecordButton().IsChecked(m_recording.load());

            auto const anyLaunched = std::any_of(m_launchViews.begin(), m_launchViews.end(), [](auto const& entry)
            {
                return entry.second.Mode != seq::TrackPlayMode::Timeline;
            });

            BackToTimelineButton().Visibility(anyLaunched ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            {
                std::scoped_lock guard{ m_inputLock };
                auto const heard = std::any_of(m_heard.begin(), m_heard.end(), [](auto const& entry) { return !entry.second.empty(); });
                CaptureButton().IsEnabled(heard);
            }

            RecordingStatus().Visibility(m_recording || m_slotTake.has_value() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (m_recording)
            {
                RecordingStatusText().Text(res::FormatString(L"RecordingStatusFormat", m_recordingPreview.size()));
            }

            auto const on = seq::AppSettings::Current().MetronomeEnabled();
            MetronomeToggle().IsChecked(on);
            ColorMetronome();
            UpdateLiveTransposeButton();
            UpdateStageView();

            // A setlist's song waiting for Stop, and the transpose a setlist's song starts with
            // again after Stop (MainWindowSetlist.cpp).
            SetlistTransportChanged();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the transport.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateDisplays(int64_t tick) noexcept
    {
        try
        {
            PositionText().Text(winrt::hstring{ seq::PositionLabel(m_doc.Meter, tick) });

            seq::TempoMap const tempo{ m_doc.Tempo };
            TimeText().Text(winrt::hstring{ FormatTime(tempo.SecondsAtTick(tick)) });

            auto const bpm = TempoNow(tick);
            TempoText().Text(winrt::hstring{ std::format(L"{:.2f}", bpm) });

            auto const& meter = seq::MeterAtTick(m_doc.Meter, tick);
            MeterText().Text(winrt::hstring{ std::format(L"{}/{}", meter.Numerator, meter.Denominator) });
            UpdateLiveTempoDisplay();

            UpdateLeds();
            UpdateLaneChips(tick);
            UpdateMixer(tick);

            // Each frame while playing, and when the playhead moves while stopped.
            UpdateStageView();
            ShowChordsPlaying(tick);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the displays.")
    }

    // ---------------------------------------------------------------- recording

    seq::CommandResult MainWindow::StartRecording() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                ShowMessage(res::GetString(L"MidiNotReady"));
                RecordButton().IsChecked(false);
                return seq::CommandNotAvailable(L"MidiNotReady");
            }

            if (m_armed.empty())
            {
                ShowMessage(res::GetString(L"RecordNothingArmed"));
                RecordButton().IsChecked(false);
                return seq::CommandNotAvailable(L"RecordNothingArmed");
            }

            auto const start = m_engine->IsPlaying() ? m_engine->PositionTick() : m_position;

            {
                std::scoped_lock guard{ m_inputLock };
                m_takes.clear();

                for (auto const& id : m_armed)
                {
                    if (auto const track = seq::FindTrack(m_doc, id); track != nullptr && !track->IsFolder)
                    {
                        m_takes.emplace(id, seq::RecordingTake{ start, FilterFor(track->Source) });
                    }
                }
            }

            m_recording = true;
            m_recordingPreview.clear();
            m_recordingPreviewTrackId = *m_armed.begin();
            m_recordingPreviewStart = start;
            SetRecordedTracks(true);

            if (!m_engine->IsPlaying())
            {
                Play(start);
            }
            else
            {
                ApplyEngineSettings();
            }

            StartFrames();
            UpdateTransport();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start recording.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting recording threw.");
    }

    seq::CommandResult MainWindow::StopRecording() noexcept
    {
        try
        {
            if (!m_recording)
            {
                return seq::CommandDone();
            }

            m_recording = false;

            auto const end = m_engine != nullptr && m_engine->IsPlaying() ? m_engine->PositionTick() : m_position;

            // The last of what the tracks played, up to where the take ends, and nothing they
            // played sounding past it.
            RecordPlayedNotes(end);
            SetRecordedTracks(false);

            std::map<std::wstring, seq::RecordingTake> takes{};

            {
                std::scoped_lock guard{ m_inputLock };
                takes.swap(m_takes);
            }

            for (auto& [trackId, take] : takes)
            {
                take.CutPlayed(end);
            }

            m_recordingPreview.clear();
            m_recordingPreviewTrackId.clear();

            seq::ChangeList changes{};
            auto const before = TracksBeforeEdit();
            auto const objectsBefore = seq::CaptureCommandObjectIds(m_doc);
            size_t notes{ 0 };

            for (auto& [trackId, take] : takes)
            {
                if (take.IsEmpty())
                {
                    continue;
                }

                auto const track = seq::FindTrack(m_doc, trackId);

                if (track == nullptr)
                {
                    continue;
                }

                auto const source = m_directory->Resolve(track->Source.Endpoint);
                auto const detail = source.has_value() ? source->Live.Name : track->Source.Endpoint.Name;

                auto clip = take.Finish(std::max(end, take.StartTick() + 1), m_doc.Meter, seq::NewId(L"c"), NextClipName(), detail);
                notes += clip.Notes.size();

                auto const clipId = clip.Id;
                auto const at = take.PlacementTick();

                changes.push_back(seq::MakeClipPresenceChange(clip, true));
                m_doc.Clips.push_back(std::move(clip));

                auto target = seq::FindTrack(m_doc, trackId);
                target->Timeline.push_back(seq::Placement{ clipId, at, 0 });
                std::stable_sort(target->Timeline.begin(), target->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });
            }

            ApplyEngineSettings();
            UpdateTransport();

            if (changes.empty())
            {
                ShowMessage(res::GetString(L"RecordedNothing"));
                InvalidateArrange();
                return seq::CommandDone();
            }

            changes.push_back(TracksChange(before));
            if (!Commit(std::wstring{ res::GetString(L"UndoRecord") }, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The recording was refused.");
            }
            ShowMessage(res::FormatString(L"RecordedFormat", notes));
            return seq::CommandDoneWithAdditions(std::wstring{ res::GetString(L"UndoRecord") }, objectsBefore, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish recording.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Finishing recording threw.");
    }

    // ---------------------------------------------------------------- recording into a slot

    _Use_decl_annotations_
    void MainWindow::StartSlotRecording(std::wstring const& trackId, size_t scene) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                ShowMessage(res::GetString(L"MidiNotReady"));
                return;
            }

            if (m_recording || m_slotTake.has_value())
            {
                ShowMessage(res::GetString(L"SlotRecordingBusy"));
                return;
            }

            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || scene >= m_doc.Scenes.size() || !m_armed.contains(trackId))
            {
                return;
            }

            auto const filter = FilterFor(track->Source);
            auto const barTicks = seq::TicksPerBar(seq::MeterAtTick(m_doc.Meter, m_position));
            auto const length = static_cast<int64_t>(seq::AppSettings::Current().SlotRecordBars()) * barTicks;

            // The track goes quiet where the take starts, so only the take is heard on it.
            int64_t start{ 0 };

            if (m_engine->IsPlaying())
            {
                start = m_engine->NextLaunchPoint(LaunchQuantize());
                m_engine->StopTrackAt(trackId, start);
            }
            else
            {
                // From the start of the playhead's bar, so the take starts with the music.
                start = seq::TickAtBar(m_doc.Meter, seq::BarPositionAtTick(m_doc.Meter, m_position).Bar);
                m_engine->StopTrack(trackId, 0);
                Play(start);
            }

            // The clip is in the slot from the start, so the engine can play it the moment the take
            // ends. It becomes an undo step only when the take is finished.
            auto clip = seq::MakeNotesClip(NextClipName(), length);
            clip.Loop = true;
            clip.Origin = seq::ClipOrigin::Recorded;
            auto const clipId = clip.Id;

            m_doc.Clips.push_back(std::move(clip));

            auto target = seq::FindTrack(m_doc, trackId);
            target->Slots.resize(m_doc.Scenes.size());
            target->Slots[scene] = clipId;

            {
                std::scoped_lock guard{ m_inputLock };
                m_slotInput = SlotInput{ trackId, start, length, seq::RecordingTake{ start, filter } };
            }

            SlotTake take{};
            take.TrackId = trackId;
            take.Scene = scene;
            take.ClipId = clipId;
            take.Start = start;
            take.Length = length;
            take.BarTicks = std::max<int64_t>(1, barTicks);
            take.LastSeen = m_engine->UnwrappedTickAtTime(midi2::MidiClock::Now());
            take.StartedAt = std::chrono::steady_clock::now();
            m_slotTake = take;
            m_slotRecording = true;

            DocumentChanged();
            ApplyEngineSettings();
            StartFrames();
            UpdateTransport();
            InvalidateLaunchers();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start recording into the slot.")
    }

    std::optional<seq::SlotRecording> MainWindow::SlotRecordingView() const
    {
        if (!m_slotTake.has_value())
        {
            return std::nullopt;
        }

        auto const& take = *m_slotTake;
        auto const now = take.LastSeen;
        auto const bars = take.Length / take.BarTicks;

        seq::SlotRecording view{};
        view.TrackId = take.TrackId;
        view.Scene = take.Scene;

        if (now < take.Start)
        {
            // Still to start: the bar it starts on.
            auto const bar = seq::BarPositionAtTick(m_doc.Meter, m_position + (take.Start - now)).Bar;
            view.Caption = std::vformat(std::wstring_view{ m_textBarFormat }, std::make_wformat_args(bar));
        }
        else
        {
            auto const bar = std::min<int64_t>((now - take.Start) / take.BarTicks + 1, bars);
            view.Progress = static_cast<double>(now - take.Start) / static_cast<double>(take.Length);
            view.Caption = std::wstring{ res::FormatString(L"SlotProgressFormat", bar, bars) };
        }

        return view;
    }

    void MainWindow::UpdateSlotRecording() noexcept
    {
        try
        {
            if (!m_slotTake.has_value() || m_engine == nullptr)
            {
                return;
            }

            if (!m_engine->IsPlaying())
            {
                FinishSlotRecording(SlotTakeEnd::Stopped);
                return;
            }

            auto& take = *m_slotTake;
            auto const now = m_engine->UnwrappedTickAtTime(midi2::MidiClock::Now());
            auto const end = take.Start + take.Length;
            take.LastSeen = now;

            // Once the track has gone quiet for the take, the take is queued to loop from its end.
            // Queued any sooner, it would replace the stop.
            if (!take.LaunchQueued && now >= take.Start)
            {
                m_engine->LaunchClipAt(take.TrackId, take.ClipId, end, static_cast<int32_t>(take.Scene));
                take.LaunchQueued = true;
            }

            auto const bpm = seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(m_position);
            auto const margin = static_cast<int64_t>(bpm / 60.0 * static_cast<double>(seq::TicksPerQuarterNote) * SlotPublishSeconds);

            if (!take.Published && now >= end - margin)
            {
                seq::Clip soFar{};

                {
                    std::scoped_lock guard{ m_inputLock };

                    if (m_slotInput.has_value())
                    {
                        soFar = m_slotInput->Take.LoopSoFar(take.Length, now);
                    }
                }

                if (auto clip = seq::FindClip(m_doc, take.ClipId); clip != nullptr)
                {
                    clip->Notes = std::move(soFar.Notes);
                    clip->Events = std::move(soFar.Events);
                    Publish();
                }

                take.Published = true;
            }

            if (now >= end)
            {
                FinishSlotRecording(SlotTakeEnd::ReachedEnd);
                return;
            }

            // As the comps put it: Recording Lead into scene 3, Break (2 of 4 bars).
            auto const track = seq::FindTrack(m_doc, take.TrackId);
            auto const name = track != nullptr ? track->Name : std::wstring{};
            auto sceneText = std::to_wstring(take.Scene + 1);

            if (take.Scene < m_doc.Scenes.size() && !m_doc.Scenes[take.Scene].Name.empty())
            {
                sceneText += L", " + m_doc.Scenes[take.Scene].Name;
            }

            auto const bars = take.Length / take.BarTicks;

            if (now < take.Start)
            {
                RecordingStatusText().Text(res::FormatString(L"SlotRecordingWaitingFormat", name, sceneText));
            }
            else
            {
                auto const bar = std::min<int64_t>((now - take.Start) / take.BarTicks + 1, bars);
                RecordingStatusText().Text(res::FormatString(L"SlotRecordingStatusFormat", name, sceneText, bar, bars));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the recording.")
    }

    _Use_decl_annotations_
    void MainWindow::FinishSlotRecording(SlotTakeEnd how) noexcept
    {
        try
        {
            if (!m_slotTake.has_value())
            {
                return;
            }

            auto& current = *m_slotTake;

            // Selected while recording: the take ends at the end of the bar it's in, and goes on
            // recording until then.
            if (how == SlotTakeEnd::Early && m_engine != nullptr && m_engine->IsPlaying() && current.LastSeen >= current.Start)
            {
                auto const bars = (current.LastSeen - current.Start) / current.BarTicks + 1;
                auto const length = std::min(current.Length, bars * current.BarTicks);

                if (length < current.Length)
                {
                    current.Length = length;

                    {
                        std::scoped_lock guard{ m_inputLock };

                        if (m_slotInput.has_value())
                        {
                            m_slotInput->Length = length;
                        }
                    }

                    if (current.LaunchQueued)
                    {
                        m_engine->LaunchClipAt(current.TrackId, current.ClipId, current.Start + length, static_cast<int32_t>(current.Scene));
                    }
                }

                return;
            }

            auto const take = current;
            m_slotTake.reset();
            m_slotRecording = false;

            std::optional<SlotInput> input{};

            {
                std::scoped_lock guard{ m_inputLock };
                input.swap(m_slotInput);
            }

            // Stopped part way, the take keeps the bars it reached.
            auto length = take.Length;

            if (how != SlotTakeEnd::ReachedEnd)
            {
                auto const played = std::max<int64_t>(0, take.LastSeen - take.Start);
                auto const bars = std::max<int64_t>(1, (played + take.BarTicks - 1) / take.BarTicks);
                length = std::min(take.Length, bars * take.BarTicks);
            }

            seq::Clip clip{};

            if (input.has_value())
            {
                clip = input->Take.FinishLoop(length, take.ClipId, std::wstring{}, std::wstring{});
            }

            auto track = seq::FindTrack(m_doc, take.TrackId);
            auto provisional = seq::FindClip(m_doc, take.ClipId);
            auto const inSlot = track != nullptr && take.Scene < track->Slots.size() && track->Slots[take.Scene] == take.ClipId;
            auto const ours = inSlot && provisional != nullptr;

            if (!ours || (clip.Notes.empty() && clip.Events.empty()))
            {
                // Nothing played, or an undo took the slot away while recording: nothing to keep.
                if (inSlot)
                {
                    track->Slots[take.Scene].clear();
                }

                std::erase_if(m_doc.Clips, [&take](seq::Clip const& c) { return c.Id == take.ClipId; });

                if (m_engine != nullptr && m_engine->IsPlaying() && how != SlotTakeEnd::Stopped)
                {
                    if (take.LaunchQueued)
                    {
                        m_engine->StopTrack(take.TrackId, 0);
                    }
                    else
                    {
                        m_engine->ReturnToTimeline(take.TrackId, 0);
                    }
                }

                DocumentChanged();
                ApplyEngineSettings();
                UpdateTransport();
                ShowMessage(res::GetString(ours ? L"RecordedNothing" : L"SlotRecordingLost"));
                return;
            }

            auto const source = m_directory->Resolve(track->Source.Endpoint);
            clip.Name = provisional->Name;
            clip.Color = provisional->Color;
            clip.Seed = provisional->Seed;
            clip.OriginDetail = source.has_value() ? source->Live.Name : track->Source.Endpoint.Name;
            *provisional = clip;

            // One undo step for the take: the clip, and the slot that holds it.
            seq::Sequence before{};
            before.Tracks = TracksBeforeEdit();

            if (auto slotTrack = seq::FindTrack(before, take.TrackId); slotTrack != nullptr)
            {
                slotTrack->Slots[take.Scene].clear();
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(clip, true));
            changes.push_back(TracksChange(std::move(before.Tracks)));
            if (!Commit(std::wstring{ res::GetString(L"UndoRecordIntoSlot") }, std::move(changes)))
            {
                return;
            }

            if (m_engine != nullptr && m_engine->IsPlaying() && how != SlotTakeEnd::Stopped && !take.LaunchQueued)
            {
                m_engine->LaunchClipAt(take.TrackId, take.ClipId, take.Start + length, static_cast<int32_t>(take.Scene));
            }

            ApplyEngineSettings();
            UpdateTransport();
            ShowMessage(res::FormatString(L"RecordedIntoSlotFormat", clip.Notes.size(), take.Scene + 1));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish recording into the slot.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSourceMessage(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (!words || !wordCount || wordCount > 4) { return; }
        if (auto routes = m_midiScriptRoutes.load(); routes && !routes->Inputs.empty())
        {
            if (auto input = routes->Inputs.find(endpointId); input != routes->Inputs.end())
            {
                input->second->Receive(words, wordCount, timestamp);
                return;
            }
        }
        OnInputForward(endpointId, timestamp, words, wordCount, {}, false);
    }

    _Use_decl_annotations_
    void MainWindow::OnInputForward(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount, seq::ScriptValues const& run, bool scripted) noexcept
    {
        try
        {
            if (m_sources && m_sources->GroupIsOff(endpointId, words[0])) { return; }
            // The clock this sequence follows goes to the engine, not to recording.
            if ((words[0] >> 28) == 0x1)
            {
                auto followed{ false };

                {
                    std::scoped_lock guard{ m_inputLock };
                    followed = !m_followSourceId.empty() && SameEndpoint(m_followSourceId, endpointId) && ((words[0] >> 24) & 0x0F) == m_followGroup;
                }

                if (followed)
                {
                    OnFollowedClock(timestamp, words[0]);
                    return;
                }
            }

            // Set transpose source's Learn, then the keys that set live transpose: neither plays,
            // records or reaches an arpeggiator (MainWindowTransposeSource.cpp).
            if (HearTransposeLearn(endpointId, words, wordCount) || HearTransposeSource(endpointId, timestamp, words, wordCount))
            {
                return;
            }

            // Controller Learn, then the controllers that move generators' settings
            // (MainWindowLiveControls.cpp): neither plays nor records.
            if (HearControllerLearn(endpointId, words, wordCount) || HearLiveControls(endpointId, words, wordCount))
            {
                return;
            }

            // A note field waiting for a key (MainWindowNoteField.cpp), and the Chords window's
            // MIDI input (MainWindowChordsMidiInput.cpp). The keys still play on.
            HearNoteListen(endpointId, words, wordCount);
            HearChordListen(endpointId, words, wordCount);

            auto const routes = m_midiScriptRoutes.load();
            seq::DispatchTrackScripts(routes.get(), words, wordCount, timestamp, run, scripted, [&](std::wstring const& track)
            {
                std::scoped_lock guard{ m_inputLock };
                return seq::ListensToScriptInput(track, endpointId, m_echoRoutes, m_arpeggiatorRoutes, SameEndpoint);
            }, [&](seq::ScriptTrackSelection tracks) { OnTrackForward(endpointId, timestamp, words, wordCount, tracks); });
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackForward(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount, seq::ScriptTrackSelection tracks) noexcept
    {
        try
        {
            // Keep played notes in (MainWindowKeepNotes.cpp): the key and chord a note lands in,
            // asked of the engine before the input lock.
            auto const harmony = PlayedHarmonyFor(timestamp, words, wordCount);
            auto const* const playedHarmony = harmony.has_value() ? &*harmony : nullptr;

            // Keys for arpeggiators go to the engine. A track whose arpeggiator is playing them
            // doesn't echo or record them: it plays, and records, the arpeggiator's notes.
            std::vector<std::wstring> arpeggiated{};

            for (auto& id : FeedArpeggiators(endpointId, words, wordCount, playedHarmony, tracks))
            {
                if (m_engine != nullptr && m_engine->IsArpeggiating(id))
                {
                    arpeggiated.push_back(std::move(id));
                }
            }

            auto const tick = m_engine != nullptr && m_recording ? m_engine->TickAtTime(timestamp) : -1;
            auto const slotTick = m_engine != nullptr && m_slotRecording ? m_engine->UnwrappedTickAtTime(timestamp) : -1;

            std::scoped_lock guard{ m_inputLock };

            // Forgets a key the track echoed, now let go, sending the note-off it echoed it with
            // when asked.
            auto const letGo = [&](std::wstring const& trackId, uint32_t key, bool send)
            {
                auto const notes = m_echoedNotes.find(trackId);

                if (notes == m_echoedNotes.end())
                {
                    return;
                }

                if (auto const off = notes->second.Offs.find(key); off != notes->second.Offs.end())
                {
                    if (send)
                    {
                        SendNow(notes->second.Destination, off->second.data(), OffWordCount(off->second), tracks.PreserveTimestamp ? timestamp : 0);
                        TapPerformance(trackId, notes->second.Destination, off->second.data(), OffWordCount(off->second));
                    }

                    notes->second.Offs.erase(off);
                }

                if (notes->second.Offs.empty())
                {
                    m_echoedNotes.erase(notes);
                }
            };

            for (auto const& route : m_echoRoutes)
            {
                if (!tracks.Includes(route.TrackId, route.NeedsScript) || (tracks.Only.empty() && !SameEndpoint(route.SourceId, endpointId)) || !seq::PassesRecordFilter(route.Filter, words, wordCount))
                {
                    continue;
                }

                // The note as this track keeps it: what's echoed, recorded and kept for Capture.
                // A key let go while another key holds the note it went to sends nothing.
                std::array<uint32_t, 4> kept{};
                std::copy_n(words, wordCount, kept.begin());

                if (!seq::KeepPlayedNote(m_echoKeepers, route.TrackId, route.Keep, route.Transposes, playedHarmony, kept.data(), wordCount))
                {
                    continue;
                }

                auto const* const played = kept.data();
                auto const note = EchoNoteOf(played, wordCount);

                if (std::find(arpeggiated.begin(), arpeggiated.end(), route.TrackId) != arpeggiated.end())
                {
                    // A key echoed before the track's arpeggiator took over still gets its note-off.
                    if (note.has_value() && !note->On)
                    {
                        letGo(route.TrackId, note->Key, true);
                    }

                    continue;
                }

                if (route.Echo)
                {
                    SendNow(route.Destination, played, wordCount, tracks.PreserveTimestamp ? timestamp : 0);
                    TapPerformance(route.TrackId, route.Destination, played, wordCount);

                    if (note.has_value() && note->On)
                    {
                        auto& notes = m_echoedNotes[route.TrackId];

                        if (notes.Offs.empty())
                        {
                            notes.SourceId = route.SourceId;
                            notes.Destination = route.Destination;
                        }

                        notes.Offs[note->Key] = note->Off;
                    }
                    else if (note.has_value())
                    {
                        letGo(route.TrackId, note->Key, false);
                    }
                }

                if (tick >= 0)
                {
                    if (auto take = m_takes.find(route.TrackId); take != m_takes.end())
                    {
                        take->second.Add(tick, played, wordCount);
                    }
                }

                // A slot take keeps what's played from just before its start until its end.
                if (slotTick >= 0 && m_slotInput.has_value() && m_slotInput->TrackId == route.TrackId &&
                    slotTick >= m_slotInput->Start - SlotEarlyTicks && slotTick < m_slotInput->Start + m_slotInput->Length)
                {
                    m_slotInput->Take.Add(slotTick, played, wordCount);
                }

                auto& heard = m_heard[route.TrackId];

                HeardMessage message{};
                message.Timestamp = timestamp;
                message.WordCount = wordCount;
                std::copy_n(played, wordCount, message.Words.begin());
                heard.push_back(message);

                auto const frequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());

                while (heard.size() > MaximumHeardMessages ||
                    (!heard.empty() && static_cast<double>(timestamp - heard.front().Timestamp) / frequency > HeardSeconds))
                {
                    heard.pop_front();
                }
            }
        }
        catch (...)
        {
        }
    }

    // On the input thread: pulses set the pace, and the rest run the transport.
    _Use_decl_annotations_
    void MainWindow::OnFollowedClock(uint64_t timestamp, uint32_t word0) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            switch ((word0 >> 16) & 0xFF)
            {
            case 0xF8:
                m_engine->FollowPulse(timestamp);
                return;

            case 0xFA:
                m_engine->FollowStart(timestamp);
                break;

            case 0xFB:
                m_engine->FollowContinue(timestamp);
                break;

            case 0xFC:
                m_engine->FollowStop(timestamp);
                break;

            case 0xF2:
                m_engine->FollowSongPosition(timestamp, ((word0 & 0x7F) << 7) | ((word0 >> 8) & 0x7F));
                break;

            default:
                return;
            }

            // The transport moved without the window moving it.
            if (m_uiQueue != nullptr)
            {
                m_uiQueue.TryEnqueue([weak = get_weak()]()
                {
                    if (auto window = weak.get())
                    {
                        window->OnFollowedTransport();
                    }
                });
            }
        }
        catch (...)
        {
        }
    }

    void MainWindow::OnFollowedTransport() noexcept
    {
        try
        {
            if (m_engine == nullptr || m_closing)
            {
                return;
            }

            if (m_engine->IsPlaying())
            {
                StartFrames();
            }
            else
            {
                m_position = m_engine->PositionTick();
                UpdateDisplays(m_position);
                UpdatePlayhead();
                InvalidateArrange();
            }

            UpdateTransport();
            UpdateClockStatus();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to follow the other device's transport.")
    }

    void MainWindow::UpdateEchoRoutes() noexcept
    {
        try { PrepareTrackScripts(); }
        catch (...) { LOG_CAUGHT_EXCEPTION(); return; }
        UpdateArpeggiatorRoutes();
        UpdateTransposeRoute();
        UpdateLiveControlRoutes();
        UpdateKeepingNotes();

        try
        {
            std::vector<EchoRoute> routes{};

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (track.IsFolder || !m_armed.contains(track.Id) || track.Source.Endpoint.IsEmpty())
                {
                    return true;
                }

                EchoRoute route{};
                route.NeedsScript = track.Script && track.Script->Enabled;
                route.TrackId = track.Id;
                route.SourceId = m_directory->ResolveId(track.Source.Endpoint);
                route.Filter = FilterFor(track.Source);
                route.Destination = track.Destination;
                route.Echo = track.Source.Echo && !track.Destination.Endpoint.IsEmpty();
                route.Keep = track.Source.KeepNotes;
                route.Transposes = track.Transpose;

                if (!route.SourceId.empty())
                {
                    routes.push_back(std::move(route));
                }

                return true;
            });

            std::vector<std::pair<seq::TrackDestination, std::array<uint32_t, 2>>> offs{};

            {
                std::scoped_lock guard{ m_inputLock };
                m_echoRoutes = std::move(routes);

                // A track no longer armed forgets what its keys were moved to: the note-offs below
                // end what they started.
                std::erase_if(m_echoKeepers, [this](auto const& keeper)
                {
                    return std::none_of(m_echoRoutes.begin(), m_echoRoutes.end(), [&](EchoRoute const& route) { return route.TrackId == keeper.first; });
                });

                for (auto it = m_heard.begin(); it != m_heard.end();)
                {
                    it = m_armed.contains(it->first) ? std::next(it) : m_heard.erase(it);
                }

                // A key held while its track stops echoing it, or starts echoing it somewhere else,
                // would never get its note-off: it gets it now, where its note-on went.
                for (auto it = m_echoedNotes.begin(); it != m_echoedNotes.end();)
                {
                    auto& notes = it->second;
                    auto const route = std::find_if(m_echoRoutes.begin(), m_echoRoutes.end(), [&](EchoRoute const& candidate) { return candidate.TrackId == it->first; });
                    auto const same = route != m_echoRoutes.end() && route->Echo && route->Destination == notes.Destination && SameEndpoint(route->SourceId, notes.SourceId);

                    for (auto off = notes.Offs.begin(); off != notes.Offs.end();)
                    {
                        if (same && seq::PassesRecordFilter(route->Filter, off->second.data(), OffWordCount(off->second)))
                        {
                            ++off;
                            continue;
                        }

                        offs.emplace_back(notes.Destination, off->second);
                        TapPerformance(it->first, notes.Destination, off->second.data(), OffWordCount(off->second));
                        off = notes.Offs.erase(off);
                    }

                    it = notes.Offs.empty() ? m_echoedNotes.erase(it) : std::next(it);
                }
            }

            for (auto const& [destination, off] : offs)
            {
                SendNow(destination, off.data(), OffWordCount(off));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update what's echoed.")
    }

    _Use_decl_annotations_
    void MainWindow::SendNow(seq::TrackDestination const& destination, uint32_t const* words, uint8_t wordCount, uint64_t timestamp) noexcept
    {
        // Any thread. Sends in the protocol the destination group speaks.
        try
        {
            if (m_output == nullptr || destination.Endpoint.IsEmpty() || words == nullptr || wordCount == 0 || wordCount > 4)
            {
                return;
            }

            std::array<uint32_t, 4> message{};
            std::copy_n(words, wordCount, message.begin());
            seq::ApplyDestination(destination, message, wordCount);

            auto midi2 = true;

            switch (destination.Protocol)
            {
            case seq::ProtocolChoice::Midi1:
                midi2 = false;
                break;

            case seq::ProtocolChoice::Midi2:
                midi2 = true;
                break;

            default:
                midi2 = m_directory->Lookup(destination.Endpoint, destination.Group).SpeaksMidi2;
                break;
            }

            auto const translated = midi2
                ? seq::TranslateToMidi2(message.data(), wordCount)
                : seq::TranslateToMidi1(message.data(), wordCount);

            for (uint8_t i = 0; i < translated.Count; ++i)
            {
                m_output->Send(destination.Endpoint, timestamp, translated.Messages[i].data(), translated.WordCounts[i]);
            }

            // Nothing sent now waits for the engine's next sweep.
            m_output->Flush();
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::AuditionNote(uint8_t note, bool on) noexcept
    {
        try
        {
            auto const track = EditorTrack();

            if (track == nullptr || track->Destination.Endpoint.IsEmpty())
            {
                return;
            }

            seq::Note value{};
            value.Number = note;
            value.Channel = static_cast<uint8_t>(std::max<int8_t>(0, track->Destination.Channel));
            value.Velocity = 0xC000;

            uint32_t words[2]{};

            if (on)
            {
                seq::BuildNoteOn(value, track->Destination.Group, words);
            }
            else
            {
                seq::BuildNoteOff(value, track->Destination.Group, words);
            }

            SendNow(track->Destination, words, 2);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a note.")
    }

    _Use_decl_annotations_
    std::filesystem::path MainWindow::SiblingToolPath(std::wstring const& executable) const
    {
        // Installed beside this app. A developer build looks in the tool's own output folder,
        // which sits beside this app's: out\<tool>\<platform>\<configuration>.
        auto const folder = std::filesystem::path{ ExecutableFolder() };
        auto path = folder / (executable + L".exe");

        if (!std::filesystem::exists(path) && folder.has_parent_path() && folder.parent_path().has_parent_path())
        {
            auto const configuration = folder.filename();
            auto const platform = folder.parent_path().filename();
            auto const tools = folder.parent_path().parent_path().parent_path();

            path = tools / executable / platform / configuration / (executable + L".exe");
        }

        return std::filesystem::exists(path) ? path : std::filesystem::path{};
    }

    _Use_decl_annotations_
    void MainWindow::LaunchKeyboard(std::wstring const& endpointId, uint8_t group, int8_t channel, std::wstring const& programsFromId, uint8_t programsGroup) noexcept
    {
        try
        {
            auto const keyboard = SiblingToolPath(L"midikeyboard");

            if (keyboard.empty())
            {
                ShowMessage(res::GetString(L"KeyboardNotFound"));
                return;
            }

            std::wstring arguments{};

            // MIDI Keyboard asks the device it plays to, and the one it gets program names from,
            // for their sound names with MIDI-CI. Neither may be a group turned off in Studio setup.
            auto const turnedOff = [this](std::wstring const& id, uint8_t const groupIndex)
            {
                return (GroupsTurnedOff(seq::EndpointRef{ std::wstring{}, id }, true) & (1u << (groupIndex & 0x0F))) != 0;
            };

            if (!endpointId.empty())
            {
                if (turnedOff(endpointId, group))
                {
                    ShowMessage(res::GetString(L"KeyboardTurnedOff"));
                    return;
                }

                arguments = L"\"" + endpointId + L"\" --group " + std::to_wstring(static_cast<uint32_t>(group) + 1);

                if (channel >= 0)
                {
                    arguments += L" --channel " + std::to_wstring(static_cast<int32_t>(channel) + 1);
                }

                // MIDI-CI program names come from the device the notes end up on.
                if (!programsFromId.empty() && _wcsicmp(programsFromId.c_str(), endpointId.c_str()) != 0 && !turnedOff(programsFromId, programsGroup))
                {
                    arguments += L" --programs-from \"" + programsFromId + L"\" --programs-group " + std::to_wstring(static_cast<uint32_t>(programsGroup) + 1);
                }
            }

            auto const path = keyboard.wstring();

            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOASYNC;
            info.lpVerb = L"open";
            info.lpFile = path.c_str();
            info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
            info.nShow = SW_SHOWNORMAL;

            if (!::ShellExecuteExW(&info))
            {
                ShowMessage(res::GetString(L"KeyboardNotFound"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open MIDI Keyboard.")
    }

    seq::LaunchQuantize MainWindow::LaunchQuantize() const noexcept
    {
        auto const ticks = seq::AppSettings::Current().LaunchQuantizeTicks();

        // Whole bars follow the meter, so they're counted in bars rather than ticks.
        switch (ticks)
        {
        case 3840:
            return -1;

        case 7680:
            return -2;

        case 15360:
            return -4;

        default:
            return static_cast<seq::LaunchQuantize>(ticks);
        }
    }

    _Use_decl_annotations_
    std::wstring MainWindow::DescribeDestination(seq::Track const& track) const
    {
        if (track.Destination.Endpoint.IsEmpty())
        {
            return std::wstring{ res::GetString(L"NoDestination") };
        }

        auto const resolved = m_directory->Resolve(track.Destination.Endpoint);
        auto name = resolved.has_value() ? resolved->Live.Name : track.Destination.Endpoint.Name;

        if (name.empty())
        {
            name = std::wstring{ res::GetString(L"UnknownEndpoint") };
        }

        std::wstring text = name;

        // On a device with several destination groups, such as an interface with several MIDI
        // ports, the function block's name (or the group terminal block's) says which one this
        // is. Only when no other group has the same name, or it says nothing a number doesn't.
        std::wstring groupName{};

        if (resolved.has_value() && resolved->Live.DestinationGroupCount() > 1)
        {
            auto const& live = resolved->Live;
            auto const group = static_cast<int32_t>(track.Destination.Group & 0x0F);
            auto const& candidate = live.GroupName(group, false);
            auto shared = candidate.empty() || candidate == name;

            for (int32_t other = 0; other < 16 && !shared; ++other)
            {
                shared = other != group && live.DestinationGroups[other] && live.GroupName(other, false) == candidate;
            }

            if (!shared)
            {
                groupName = candidate;
            }
        }

        if (!groupName.empty())
        {
            text += L" \u00B7 " + groupName;
        }
        else if (track.Destination.Group > 0)
        {
            text += L" \u00B7 " + std::wstring{ res::FormatString(L"GroupShortFormat", static_cast<uint32_t>(track.Destination.Group) + 1) };
        }

        if (track.Destination.Channel >= 0)
        {
            text += L" \u00B7 " + std::wstring{ res::FormatString(L"ChannelShortFormat", static_cast<int32_t>(track.Destination.Channel) + 1) };
        }

        if (!resolved.has_value())
        {
            text += L" " + std::wstring{ res::GetString(L"NotConnectedSuffix") };
        }
        else if (DestinationTurnedOff(track.Destination))
        {
            text += L" " + std::wstring{ res::GetString(L"TurnedOffSuffix") };
        }

        return text;
    }

    _Use_decl_annotations_
    std::wstring MainWindow::DescribeSource(seq::Track const& track) const
    {
        if (track.Source.Endpoint.IsEmpty())
        {
            return std::wstring{ res::GetString(L"NoSource") };
        }

        auto const resolved = m_directory->Resolve(track.Source.Endpoint);
        auto name = resolved.has_value() ? resolved->Live.Name : track.Source.Endpoint.Name;

        if (name.empty())
        {
            name = std::wstring{ res::GetString(L"UnknownEndpoint") };
        }

        std::wstring text = res::FormatString(L"RecordingFromFormat", name).c_str();

        if (!resolved.has_value())
        {
            text += L" " + std::wstring{ res::GetString(L"NotConnectedSuffix") };
        }
        else if (SourceTurnedOff(track.Source))
        {
            text += L" " + std::wstring{ res::GetString(L"TurnedOffSuffix") };
        }

        return text;
    }

    // ---------------------------------------------------------------- the metronome

    void MainWindow::ShowMetronomeFlyout()
    {
        auto& settings = seq::AppSettings::Current();

        controls::StackPanel panel{};
        panel.Spacing(10);
        panel.Width(280);

        controls::TextBlock title{};
        title.Text(res::GetString(L"MetronomeTitle"));
        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        panel.Children().Append(title);

        controls::ComboBox endpoint{};
        endpoint.Header(winrt::box_value(res::GetString(L"MetronomeEndpoint")));
        endpoint.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        endpoint.ItemTemplate(RootGrid().Resources().Lookup(winrt::box_value(L"EndpointChoiceTemplate")).as<xaml::DataTemplate>());

        seq::EndpointRef current{ settings.MetronomeEndpointName(), settings.MetronomeEndpointId() };

        if (current.IsEmpty())
        {
            current.Id = m_directory->SynthEndpointId();
        }

        FillEndpointCombo(endpoint, false, current);
        panel.Children().Append(endpoint);

        controls::Grid row{};
        row.ColumnSpacing(8);

        controls::ColumnDefinition first{};
        first.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
        row.ColumnDefinitions().Append(first);

        controls::ColumnDefinition second{};
        second.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
        row.ColumnDefinitions().Append(second);

        controls::ComboBox group{};
        group.Header(winrt::box_value(res::GetString(L"MetronomeGroup")));
        group.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        group.ItemTemplate(RootGrid().Resources().Lookup(winrt::box_value(L"NamedChoiceTemplate")).as<xaml::DataTemplate>());
        FillGroupCombo(group, false, current, settings.MetronomeGroup(), false);
        row.Children().Append(group);

        controls::ComboBox channel{};
        channel.Header(winrt::box_value(res::GetString(L"MetronomeChannel")));
        channel.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        channel.ItemTemplate(RootGrid().Resources().Lookup(winrt::box_value(L"NamedChoiceTemplate")).as<xaml::DataTemplate>());
        FillChannelCombo(channel, settings.MetronomeChannel(), false);
        controls::Grid::SetColumn(channel, 1);
        row.Children().Append(channel);

        panel.Children().Append(row);

        auto weak = get_weak();

        // The note field every note number uses (comp 11). It names drums on channel 10.
        panel.Children().Append(MakeNoteField(NoteFieldSpec{
            .Label = res::GetString(L"MetronomeNote"),
            .Header = true,
            .Value = settings.MetronomeNote(),
            .Drums = settings.MetronomeChannel() == 9,
            .Width = 200,
            .Changed = [weak](uint8_t number)
            {
                if (auto strong = weak.get())
                {
                    seq::AppSettings::Current().MetronomeNote(number);
                    strong->ApplyEngineSettings();
                }
            } }));

        controls::CheckBox onlyRecording{};
        onlyRecording.Content(winrt::box_value(res::GetString(L"MetronomeOnlyRecording")));
        onlyRecording.IsChecked(settings.MetronomeOnlyWhileRecording());
        panel.Children().Append(onlyRecording);

        endpoint.SelectionChanged([weak, endpoint, group, current](auto&&, auto&&)
        {
            try
            {
                auto strong = weak.get();
                auto const item = endpoint.SelectedItem();

                if (!strong || item == nullptr)
                {
                    return;
                }

                // The entry for a saved device that isn't here means the saved one. None is saved
                // by its name with no id, as it always has been.
                auto chosen = seq::EndpointFromChoice(item, current);

                if (chosen.IsEmpty())
                {
                    chosen.Name = std::wstring{ midiapp::ChoiceDisplayName(item) };
                }

                seq::AppSettings::Current().MetronomeEndpoint(chosen.Id, chosen.Name);
                strong->FillGroupCombo(group, false, chosen, 0, false);
                strong->ApplyEngineSettings();
                strong->PrepareConnectionsAsync();

                // Studio setup shows which device the metronome plays on.
                strong->CheckSettingsStatePages();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the metronome's device.")
        });

        group.SelectionChanged([weak, group](auto&&, auto&&)
        {
            auto strong = weak.get();
            auto const choice = group.SelectedItem().try_as<appshared::NamedChoice>();

            if (strong && choice != nullptr)
            {
                seq::AppSettings::Current().MetronomeGroup(static_cast<uint8_t>(std::clamp(choice.Value(), 0, 15)));
                strong->ApplyEngineSettings();
                strong->CheckSettingsStatePages();
            }
        });

        channel.SelectionChanged([weak, channel](auto&&, auto&&)
        {
            auto strong = weak.get();
            auto const choice = channel.SelectedItem().try_as<appshared::NamedChoice>();

            if (strong && choice != nullptr)
            {
                seq::AppSettings::Current().MetronomeChannel(static_cast<uint8_t>(std::clamp(choice.Value(), 0, 15)));
                strong->ApplyEngineSettings();
            }
        });

        onlyRecording.Click([weak, onlyRecording](auto&&, auto&&)
        {
            if (auto strong = weak.get())
            {
                seq::AppSettings::Current().MetronomeOnlyWhileRecording(onlyRecording.IsChecked().GetBoolean());
                strong->ApplyEngineSettings();
            }
        });

        controls::Flyout flyout{};
        flyout.Content(panel);
        midiapp::UseMenuBackdrop(flyout);
        flyout.ShowAt(MetronomeMenuButton());
    }

    // ---------------------------------------------------------------- transport buttons

    _Use_decl_annotations_
    void MainWindow::OnGoToStartClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto const invocation = InvokeApplicationCommand(L"transport.goToStart", commandkit::Source::Button);
        if (invocation->Result && invocation->Result->IsDone()) { ScrollToTick(0); }
    }

    _Use_decl_annotations_
    void MainWindow::OnPlayClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"transport.playStop", commandkit::Source::Button,
            seq::ApplicationCommandArguments{ .On = PlayButton().IsChecked().GetBoolean() });
    }

    _Use_decl_annotations_
    void MainWindow::OnStopClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"transport.stop", commandkit::Source::Button);
    }

    _Use_decl_annotations_
    void MainWindow::OnRecordClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"record.record", commandkit::Source::Button,
            seq::ApplicationCommandArguments{ .On = RecordButton().IsChecked().GetBoolean() });
        UpdateTransport();
    }

    _Use_decl_annotations_
    void MainWindow::OnLoopClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"tempo.loop", commandkit::Source::Button,
            seq::ApplicationCommandArguments{ .On = LoopToggle().IsChecked().GetBoolean() });
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetLoop(bool on) noexcept
    {
        try
        {
            LoopToggle().IsChecked(on);
            auto result = ApplyEngineSettings();
            InvalidateArrange();
            return result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change looping.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Changing looping threw.");
    }

    _Use_decl_annotations_
    void MainWindow::OnMetronomeClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        seq::AppSettings::Current().MetronomeEnabled(MetronomeToggle().IsChecked().GetBoolean());
        ApplyEngineSettings();
        PrepareConnectionsAsync();
        UpdateTransport();

        // Studio setup shows the metronome's device while it's on.
        CheckSettingsStatePages();
    }

    _Use_decl_annotations_
    void MainWindow::OnMetronomeMenuClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            ShowMetronomeFlyout();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the metronome settings.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLaunchQuantizeChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        static constexpr std::array<uint32_t, 8> choices{ 0, 240, 480, 960, 1920, 3840, 7680, 15360 };

        auto const index = LaunchCombo().SelectedIndex();

        if (index >= 0 && static_cast<size_t>(index) < choices.size())
        {
            seq::AppSettings::Current().LaunchQuantizeTicks(choices[static_cast<size_t>(index)]);
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnSnapChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        auto const index = SnapCombo().SelectedIndex();

        if (index >= 0 && static_cast<size_t>(index) < std::size(seq::SnapChoices))
        {
            auto const ticks = static_cast<uint32_t>(seq::SnapChoices[static_cast<size_t>(index)].Ticks);
            seq::AppSettings::Current().SnapTicks(ticks);
            m_roll.SetSnap(ticks);
            ForEachClipEditorPane([ticks](auto& pane) { pane.m_roll.SetSnap(ticks); pane.UpdateEditorHeader(); });

            if (!m_editorClipId.empty())
            {
                UpdateEditorHeader();
            }
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnCaptureClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"record.capture", commandkit::Source::Button);
    }

    seq::CommandResult MainWindow::CapturePlayed() noexcept
    {
        try
        {
            // What the armed tracks heard, made into clips, as if it had been recorded.
            std::map<std::wstring, std::deque<HeardMessage>> heard{};

            {
                std::scoped_lock guard{ m_inputLock };
                heard.swap(m_heard);
            }

            auto const frequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            auto const bpm = seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(m_position);
            auto const ticksPerSecond = bpm / 60.0 * static_cast<double>(seq::TicksPerQuarterNote);

            seq::ChangeList changes{};
            auto const before = TracksBeforeEdit();
            auto const objectsBefore = seq::CaptureCommandObjectIds(m_doc);
            size_t notes{ 0 };

            for (auto& [trackId, messages] : heard)
            {
                if (messages.empty())
                {
                    continue;
                }

                auto const track = seq::FindTrack(m_doc, trackId);

                if (track == nullptr)
                {
                    continue;
                }

                // While playing, each message goes where it was played. While stopped, the first
                // goes at the start of the playhead's bar and the rest keep their spacing.
                auto const first = messages.front().Timestamp;
                auto const base = seq::TickAtBar(m_doc.Meter, seq::BarPositionAtTick(m_doc.Meter, m_position).Bar);

                auto const tickOf = [&](uint64_t timestamp) -> int64_t
                {
                    if (playing)
                    {
                        auto const tick = m_engine->TickAtTime(timestamp);

                        if (tick >= 0)
                        {
                            return tick;
                        }
                    }

                    return base + static_cast<int64_t>(static_cast<double>(timestamp - first) / frequency * ticksPerSecond);
                };

                seq::RecordingTake take{ tickOf(first), FilterFor(track->Source) };

                for (auto const& message : messages)
                {
                    take.Add(tickOf(message.Timestamp), message.Words.data(), message.WordCount);
                }

                if (take.IsEmpty())
                {
                    continue;
                }

                auto const end = tickOf(messages.back().Timestamp) + seq::TicksPerQuarterNote;
                auto const source = m_directory->Resolve(track->Source.Endpoint);
                auto clip = take.Finish(end, m_doc.Meter, seq::NewId(L"c"), NextClipName(), source.has_value() ? source->Live.Name : track->Source.Endpoint.Name);
                notes += clip.Notes.size();

                auto const clipId = clip.Id;
                auto const at = take.PlacementTick();

                changes.push_back(seq::MakeClipPresenceChange(clip, true));
                m_doc.Clips.push_back(std::move(clip));

                auto target = seq::FindTrack(m_doc, trackId);
                target->Timeline.push_back(seq::Placement{ clipId, at, 0 });
                std::stable_sort(target->Timeline.begin(), target->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });
            }

            UpdateTransport();

            if (changes.empty())
            {
                ShowMessage(res::GetString(L"CaptureNothing"));
                return seq::CommandNotAvailable(L"CaptureNothing");
            }

            changes.push_back(TracksChange(before));
            if (!Commit(std::wstring{ res::GetString(L"UndoCapture") }, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The captured clips were refused.");
            }
            ShowMessage(res::FormatString(L"CapturedFormat", notes));
            return seq::CommandDoneWithAdditions(std::wstring{ res::GetString(L"UndoCapture") }, objectsBefore, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to capture what was played.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Capturing the played messages threw.");
    }

    _Use_decl_annotations_
    void MainWindow::OnBackToTimelineClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (m_engine != nullptr)
        {
            m_engine->ReturnToTimeline(std::wstring{}, LaunchQuantize());
            RefreshLaunchViews();
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnSilenceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        Silence();
    }

    void MainWindow::StartFrames() noexcept
    {
        try
        {
            if (m_frames != nullptr)
            {
                m_frames->Start();
            }

            if (!m_renderingToken)
            {
                m_renderingToken = media::CompositionTarget::Rendering([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->OnDisplayFrame();
                    }
                });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start drawing frames.")
    }

    void MainWindow::StopFrames() noexcept
    {
        if (m_frames != nullptr)
        {
            m_frames->Stop();
        }

        if (m_renderingToken)
        {
            try
            {
                media::CompositionTarget::Rendering(m_renderingToken);
            }
            catch (...)
            {
            }

            m_renderingToken = {};
        }
    }

    void MainWindow::OnDisplayFrame() noexcept
    {
        try
        {
            if (m_engine == nullptr || !m_engine->IsPlaying())
            {
                return;
            }

            // Where playback is as this frame is drawn. The rest of what playing updates waits for
            // OnFrame.
            m_position = m_engine->PositionTick();
            MovePlayheadLine();
        }
        catch (...)
        {
        }
    }
}
