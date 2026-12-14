// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The arpeggiator (design section 4; its panel is comp 12): its settings where the piano roll goes, Make notes,
// and the keys played on the source of a track whose arpeggiator plays what's held. Those keys go
// to the engine. While the arpeggiator plays them, they aren't echoed or recorded; its notes are.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "SequenceArpeggiator.h"
#include "SequenceStrum.h"
#include "SequenceBlockChords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // No more notes than this wait for the window to record them.
        constexpr size_t MaximumWaitingNotes = 8192;

        // The same reach as Capture has for what's played on a source.
        constexpr size_t MaximumHeardNotes = 50000;
        constexpr double HeardSeconds = 120.0;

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

        // The source's group and channels, and notes only: that's all an arpeggiator listens to.
        seq::RecordFilter KeysFilter(seq::TrackSource const& source) noexcept
        {
            seq::RecordFilter filter{};
            filter.Group = source.Group;
            filter.Channels = source.Channels;
            filter.Notes = true;
            filter.Controllers = false;
            filter.PitchBend = false;
            filter.Pressure = false;
            filter.Program = false;
            filter.SystemExclusive = false;
            return filter;
        }
    }

    // ---------------------------------------------------------------- settings

    // Comp 12, in the four generator areas: Notes from and Octaves on the left, what it plays from
    // the keys held now in the middle, and Order and Transpose on the right. The rate is the
    // header's step, labeled Rate (MainWindowEditor.cpp). The cards are in MainWindowArpeggiatorCards.cpp.
    _Use_decl_annotations_
    void ClipEditorController::AddArpeggiatorSettings(
        controls::StackPanel const& body,
        seq::GeneratorSettings const& generator,
        std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        GeneratorAreas areas{};

        // Where the notes come from, the card the Strum and Block chords share (comp 11), with Latch.
        areas.Source = MakeSourceCard(generator, GeneratorSourceText{ L"ArpNotesFrom", L"ArpFromChordsHelp", L"ArpFromChordsNone", L"ArpFromTrackHelp", L"ArpLatchHelp" }, edit);
        areas.WhatItPlays = MakeArpOctavesCard(generator, edit);
        areas.Rhythm = MakeArpPreviewCard(generator, edit);
        areas.HowItPlays = MakeArpOrderCard(generator, edit);

        // Up or down, after the order and the octaves, whatever the notes come from.
        areas.Output = MakeTransposeCard(generator.Transpose, [weak = WeakEditor(), clipId = ClipId()]()
        {
            auto s = weak.get();
            auto const clip = s ? seq::FindClip(s->App().m_doc, clipId) : nullptr;
            return clip != nullptr ? s->ArpeggiatorPlaysNow(*clip, true) : std::vector<uint8_t>{};
        }, edit, generator.OctaveBounce);

        body.Children().Append(MakeGeneratorAreas(areas));
    }

    // ---------------------------------------------------------------- Make notes

    void ClipEditorController::MakeNotesFromArpeggiator() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !seq::PlaysAlong(*clip))
            {
                return;
            }

            if (seq::PlaysHeldKeys(*clip))
            {
                App().ShowMessage(res::GetString(seq::IsStrum(*clip) ? L"StrumHeldMakeNotes" : L"ArpHeldMakeNotes"));
                return;
            }

            auto const trackId = TrackId();
            auto const arpeggiator = *clip;
            auto const before = App().TracksBeforeEdit();

            // Each place it plays on this track gets a notes clip of its own, because what it
            // plays depends on the other track's notes there.
            std::vector<std::pair<size_t, seq::Clip>> made{};

            if (auto const track = seq::FindTrack(App().m_doc, trackId); track != nullptr)
            {
                for (size_t i = 0; i < track->Timeline.size(); ++i)
                {
                    if (track->Timeline[i].ClipId == arpeggiator.Id)
                    {
                        made.emplace_back(i, seq::MakeNotesFromArpeggiator(App().m_doc, arpeggiator, track->Timeline[i]));
                    }
                }
            }

            if (made.empty())
            {
                App().ShowMessage(res::GetString(seq::IsStrum(arpeggiator) ? L"StrumNothingPlaced" : seq::IsBlockChords(arpeggiator) ? L"BlockChordsNothingPlaced" : L"ArpNothingPlaced"));
                return;
            }

            seq::ChangeList changes{};
            auto const firstId = made.front().second.Id;
            auto track = seq::FindTrack(App().m_doc, trackId);

            for (auto& [index, notes] : made)
            {
                track->Timeline[index].ClipId = notes.Id;
                track->Timeline[index].Length = 0;
                changes.push_back(seq::MakeClipPresenceChange(notes, true));
                App().m_doc.Clips.push_back(std::move(notes));
            }

            changes.push_back(seq::MakeTracksChange(before, App().m_doc.Tracks));

            // The arpeggiator stays while a slot or another track uses it. Undo brings it back
            // either way.
            for (auto& unused : seq::RemoveUnusedClips(App().m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(unused), false));
            }

            if (!App().Commit(std::wstring{ res::GetString(L"UndoMakeNotes") }, std::move(changes)))
            {
                return;
            }
            App().OpenClipInEditor(firstId, trackId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make notes from the arpeggiator.")
    }

    // ---------------------------------------------------------------- the keys

    void MainWindow::UpdateArpeggiatorRoutes() noexcept
    {
        try
        {
            std::vector<ArpeggiatorRoute> routes{};
            std::unordered_set<std::wstring> tracks{};

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (track.IsFolder || track.Source.Endpoint.IsEmpty() || !seq::TrackHasHeldKeysArpeggiator(m_doc, track))
                {
                    return true;
                }

                ArpeggiatorRoute route{};
                route.NeedsScript = track.Script && track.Script->Enabled;
                route.TrackId = track.Id;
                route.SourceId = m_directory->ResolveId(track.Source.Endpoint);
                route.Filter = KeysFilter(track.Source);
                route.Keep = track.Source.KeepNotes;
                route.Transposes = track.Transpose;

                if (!route.SourceId.empty())
                {
                    tracks.insert(track.Id);
                    routes.push_back(std::move(route));
                }

                return true;
            });

            // A track that stops listening forgets its keys, so one that went up unheard doesn't
            // stay down.
            if (m_engine != nullptr)
            {
                for (auto const& id : m_arpeggiatorTracks)
                {
                    if (!tracks.contains(id))
                    {
                        m_engine->ForgetKeys(id);
                    }
                }
            }

            m_arpeggiatorTracks = std::move(tracks);

            std::scoped_lock guard{ m_inputLock };
            m_arpeggiatorRoutes = std::move(routes);

            // The engine forgot the keys of a track that stopped listening, so this forgets what
            // they were moved to.
            std::erase_if(m_arpeggiatorKeepers, [this](auto const& keeper) { return !m_arpeggiatorTracks.contains(keeper.first); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update what the arpeggiators listen to.")
    }

    _Use_decl_annotations_
    std::vector<std::wstring> MainWindow::FeedArpeggiators(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount, seq::PlayedHarmony const* harmony, seq::ScriptTrackSelection tracks) noexcept
    {
        // On the service's thread. Only notes, and the engine is told outside the input lock.
        std::vector<std::wstring> fed{};

        try
        {
            if (m_engine == nullptr || words == nullptr || wordCount == 0 || wordCount > 4)
            {
                return fed;
            }

            auto const type = words[0] >> 28;
            auto const status = (words[0] >> 20) & 0x0F;

            if ((type != 0x2 && type != 0x4) || (status != 0x8 && status != 0x9) || (type == 0x4 && wordCount < 2))
            {
                return fed;
            }

            // Each track's key, after Keep played notes in moved it. Nothing for a key let go
            // while another key still holds the note it went to.
            std::vector<std::optional<uint8_t>> numbers{};

            {
                std::scoped_lock guard{ m_inputLock };

                for (auto const& route : m_arpeggiatorRoutes)
                {
                    if (tracks.Includes(route.TrackId, route.NeedsScript) && (!tracks.Only.empty() || SameEndpoint(route.SourceId, endpointId)) && seq::PassesRecordFilter(route.Filter, words, wordCount))
                    {
                        std::array<uint32_t, 4> kept{};
                        std::copy_n(words, wordCount, kept.begin());
                        auto const send = seq::KeepPlayedNote(m_arpeggiatorKeepers, route.TrackId, route.Keep, route.Transposes, harmony, kept.data(), wordCount);

                        fed.push_back(route.TrackId);
                        numbers.push_back(send ? std::optional<uint8_t>{ static_cast<uint8_t>((kept[0] >> 8) & 0x7F) } : std::nullopt);
                    }
                }
            }

            // A MIDI 1.0 note on with velocity 0 is a note off.
            auto const velocity7 = words[0] & 0x7F;
            auto const on = status == 0x9 && (type == 0x4 || velocity7 > 0);
            auto const velocity = type == 0x4 ? static_cast<uint16_t>(words[1] >> 16) : static_cast<uint16_t>(seq::ScaleUp(velocity7, 7, 16));

            for (size_t i = 0; i < fed.size(); ++i)
            {
                if (!numbers[i].has_value())
                {
                    continue;
                }

                if (on)
                {
                    m_engine->PressKey(fed[i], *numbers[i], velocity);
                }
                else
                {
                    m_engine->ReleaseKey(fed[i], *numbers[i]);
                }
            }
        }
        catch (...)
        {
        }

        return fed;
    }

    // On the UI thread, each frame: what the arpeggiators played goes where the keys would have
    // gone, into a take being recorded and into what Capture can reach back for.
    void MainWindow::RecordArpeggiatedNotes() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            auto played = m_engine->TakeArpeggiated();

            if (played.empty())
            {
                return;
            }

            if (played.size() > MaximumWaitingNotes)
            {
                played.erase(played.begin(), played.end() - static_cast<ptrdiff_t>(MaximumWaitingNotes));
            }

            // Places on the timeline, worked out before the input lock: the engine has its own.
            std::vector<int64_t> ticks(played.size(), -1);
            std::vector<int64_t> slotTicks(played.size(), -1);

            for (size_t i = 0; i < played.size(); ++i)
            {
                ticks[i] = m_recording ? m_engine->TickAtTime(played[i].Timestamp) : -1;
                slotTicks[i] = m_slotRecording ? m_engine->UnwrappedTickAtTime(played[i].Timestamp) : -1;
            }

            std::scoped_lock guard{ m_inputLock };

            for (size_t i = 0; i < played.size(); ++i)
            {
                auto const& note = played[i];

                if (!m_armed.contains(note.TrackId))
                {
                    continue;
                }

                if (ticks[i] >= 0)
                {
                    if (auto take = m_takes.find(note.TrackId); take != m_takes.end())
                    {
                        take->second.Add(ticks[i], note.Words.data(), note.WordCount);
                    }
                }

                if (slotTicks[i] >= 0 && m_slotInput.has_value() && m_slotInput->TrackId == note.TrackId &&
                    slotTicks[i] >= m_slotInput->Start && slotTicks[i] < m_slotInput->Start + m_slotInput->Length)
                {
                    m_slotInput->Take.Add(slotTicks[i], note.Words.data(), note.WordCount);
                }

                // Kept in time order: they're handed over a little ahead of when they're heard.
                auto& heard = m_heard[note.TrackId];

                HeardMessage message{};
                message.Timestamp = note.Timestamp;
                message.Words = note.Words;
                message.WordCount = note.WordCount;

                auto at = heard.end();

                while (at != heard.begin() && std::prev(at)->Timestamp > message.Timestamp)
                {
                    --at;
                }

                heard.insert(at, message);

                // A latched arpeggiator plays on with no keys coming in to trim this.
                auto const frequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());

                while (heard.size() > MaximumHeardNotes ||
                    (!heard.empty() && static_cast<double>(heard.back().Timestamp - heard.front().Timestamp) / frequency > HeardSeconds))
                {
                    heard.pop_front();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to record what the arpeggiators played.")
    }
}
