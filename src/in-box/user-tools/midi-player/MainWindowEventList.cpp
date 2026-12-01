// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The event list: every event of the current file, in a window of its own that follows playback.
// The window is shared with Windows MIDI Sequencer (midi-app-shared\EventListWindow.h). It shows
// the file as it's stored, read only; the playback engine isn't touched.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "EventListWindow.h"
#include "PlayQueue.h"
#include "StringResources.h"
#include "midi_file_smf_reader.h"
#include "resource.h"

namespace res = ::midiplayer::resources;

namespace winrt::midiplayer::implementation
{
    namespace
    {
        // The words the rows need, read on the window's thread before the rows are built away
        // from it.
        struct PlayerEventWords
        {
            std::wstring Note{};
            std::wstring SongRow{};
            std::wstring TrackFormat{};
            std::wstring TypeTempo{};
            std::wstring TypeTimeSignature{};
            std::wstring TypeKeySignature{};
            std::wstring TypeSystemExclusive{};
            std::wstring TempoFormat{};
            std::wstring KeyMajorFormat{};
            std::wstring KeyMinorFormat{};
            std::wstring SysExFormat{};
            std::array<std::wstring, 10> TextKinds{};
            std::wstring TextChord{};
        };

        // A text event longer than this is cut, so one huge text can't make a row unreadable.
        constexpr size_t MaximumTextLength = 200;

        // How many bytes of a system exclusive message a row shows.
        constexpr size_t SysExBytesShown = 12;

        template <typename... TArgs>
        std::wstring Format(_In_ std::wstring const& format, TArgs&&... args)
        {
            try
            {
                return std::vformat(std::wstring_view{ format }, std::make_wformat_args(args...));
            }
            catch (...)
            {
                return format;
            }
        }

        PlayerEventWords ReadWords()
        {
            PlayerEventWords words{};
            words.Note = res::GetString(L"EventListPlayerNote");
            words.SongRow = res::GetString(L"EventListSongRow");
            words.TrackFormat = res::GetString(L"EventListTrackFormat");
            words.TypeTempo = res::GetString(L"EventListTypeTempo");
            words.TypeTimeSignature = res::GetString(L"EventListTypeTimeSignature");
            words.TypeKeySignature = res::GetString(L"EventListTypeKeySignature");
            words.TypeSystemExclusive = res::GetString(L"EventListTypeSystemExclusive");
            words.TempoFormat = res::GetString(L"EventListTempoFormat");
            words.KeyMajorFormat = res::GetString(L"EventListKeyMajorFormat");
            words.KeyMinorFormat = res::GetString(L"EventListKeyMinorFormat");
            words.SysExFormat = res::GetString(L"EventListSysExFormat");

            // By midifile::TextKind, 1 to 9; 0 is never used.
            words.TextKinds = {
                std::wstring{ res::GetString(L"EventListTextText") },
                std::wstring{ res::GetString(L"EventListTextText") },
                std::wstring{ res::GetString(L"EventListTextCopyright") },
                std::wstring{ res::GetString(L"EventListTextTrackName") },
                std::wstring{ res::GetString(L"EventListTextInstrumentName") },
                std::wstring{ res::GetString(L"EventListTextLyric") },
                std::wstring{ res::GetString(L"EventListTextMarker") },
                std::wstring{ res::GetString(L"EventListTextCuePoint") },
                std::wstring{ res::GetString(L"EventListTextProgramName") },
                std::wstring{ res::GetString(L"EventListTextDeviceName") },
            };

            words.TextChord = res::GetString(L"EventListTextChord");
            return words;
        }

        std::wstring FormatTempo(_In_ uint32_t microsecondsPerQuarterNote)
        {
            if (microsecondsPerQuarterNote == 0)
            {
                return {};
            }

            auto text = std::format(L"{:.2f}", 60000000.0 / microsecondsPerQuarterNote);

            while (!text.empty() && text.back() == L'0')
            {
                text.pop_back();
            }

            if (!text.empty() && text.back() == L'.')
            {
                text.pop_back();
            }

            return text;
        }

        // A key signature's tonic from its sharps or flats. Note names are MIDI terms, so they
        // aren't translated.
        std::wstring KeyTonic(_In_ int8_t accidentals, _In_ bool minor)
        {
            static constexpr std::array<wchar_t const*, 15> Major{
                L"Cb", L"Gb", L"Db", L"Ab", L"Eb", L"Bb", L"F", L"C", L"G", L"D", L"A", L"E", L"B", L"F#", L"C#" };
            static constexpr std::array<wchar_t const*, 15> Minor{
                L"Ab", L"Eb", L"Bb", L"F", L"C", L"G", L"D", L"A", L"E", L"B", L"F#", L"C#", L"G#", L"D#", L"A#" };

            auto const index = static_cast<size_t>(std::clamp<int32_t>(accidentals, -7, 7) + 7);
            return minor ? Minor[index] : Major[index];
        }

        std::wstring FromUtf8(_In_ std::string const& text)
        {
            if (text.empty())
            {
                return {};
            }

            std::wstring wide{ winrt::to_hstring(text) };

            if (wide.size() > MaximumTextLength)
            {
                wide.resize(MaximumTextLength);
                wide += L"\u2026";
            }

            return wide;
        }

        std::wstring HexBytes(_In_ std::span<uint8_t const> bytes)
        {
            std::wstring text{};

            for (size_t i = 0; i < bytes.size() && i < SysExBytesShown; ++i)
            {
                text += std::format(L"{}{:02X}", i == 0 ? L"" : L" ", bytes[i]);
            }

            if (bytes.size() > SysExBytesShown)
            {
                text += L" \u2026";
            }

            return text;
        }

        // Every event of the file, as rows: notes as one row each with their length, other
        // messages as they're stored, and tempo, meter, key and text from the file's meta events.
        std::shared_ptr<midiapp::EventListSnapshot> BuildRows(
            _In_ std::shared_ptr<midifile::MidiSequence const> const& sequence,
            _In_ PlayerEventWords const& words)
        {
            auto snapshot = std::make_shared<midiapp::EventListSnapshot>();
            auto& rows = snapshot->Rows;
            auto const& file = *sequence;

            snapshot->Note = words.Note;
            snapshot->TicksPerQuarterNote = file.Division.IsSmpte ? 480u : file.Division.TicksPerQuarterNote;

            for (size_t i = 0; i < file.Tracks.size(); ++i)
            {
                auto name = FromUtf8(file.Tracks[i].Name);
                snapshot->TrackNames.push_back(name.empty() ? Format(words.TrackFormat, i + 1) : name);
            }

            auto const songRow = static_cast<uint16_t>(snapshot->TrackNames.size());
            snapshot->TrackNames.push_back(words.SongRow);

            auto const trackOf = [&file, songRow](uint16_t track)
            {
                return track < file.Tracks.size() ? track : songRow;
            };

            auto const add = [&rows, &snapshot](midiapp::EventListRow const& row)
            {
                if (rows.size() >= midiapp::MaximumEventListRows)
                {
                    snapshot->Truncated = true;
                    return false;
                }

                rows.push_back(row);
                return true;
            };

            auto const meta = [&](uint32_t tick, uint16_t track, uint32_t typeText, std::wstring text)
            {
                midiapp::EventListRow row{};
                row.Tick = tick;
                row.Track = track;
                row.Kind = midiapp::EventListKind::Meta;
                row.TypeText = typeText;
                row.Text = snapshot->AddText(std::move(text));
                add(row);
            };

            // Meta events first, so at one tick a tempo comes before the notes it times.
            auto const tempoType = snapshot->AddText(words.TypeTempo);

            for (auto const& tempo : file.TempoMap)
            {
                meta(tempo.Tick, songRow, tempoType, Format(words.TempoFormat, FormatTempo(tempo.MicrosecondsPerQuarterNote)));
            }

            auto const meterType = snapshot->AddText(words.TypeTimeSignature);

            for (auto const& meter : file.TimeSignatureMap)
            {
                meta(meter.Tick, songRow, meterType, std::format(L"{}/{}", meter.Numerator, 1u << (std::min)(meter.DenominatorPowerOfTwo, uint8_t{ 6 })));
            }

            auto const keyType = snapshot->AddText(words.TypeKeySignature);

            for (auto const& key : file.KeySignatureMap)
            {
                meta(key.Tick, songRow, keyType, Format(key.IsMinor ? words.KeyMinorFormat : words.KeyMajorFormat, KeyTonic(key.Accidentals, key.IsMinor)));
            }

            std::array<uint32_t, 10> textTypes{};

            for (size_t i = 0; i < textTypes.size(); ++i)
            {
                textTypes[i] = snapshot->AddText(words.TextKinds[i]);
            }

            auto const chordType = snapshot->AddText(words.TextChord);

            for (auto const& text : file.TextEvents)
            {
                auto const kind = static_cast<size_t>(text.Kind);
                auto const type = text.Kind == midifile::TextKind::ChordSymbol ? chordType : kind < textTypes.size() ? textTypes[kind] : textTypes[1];

                meta(text.Tick, trackOf(text.TrackIndex), type, FromUtf8(text.Text));
            }

            // Messages, other than the note ons and offs the notes below stand for.
            auto const sysExType = snapshot->AddText(words.TypeSystemExclusive);

            for (auto const& event : file.Events)
            {
                if (snapshot->Truncated)
                {
                    break;
                }

                if (event.Kind == midifile::EventKind::NoteOn || event.Kind == midifile::EventKind::NoteOff)
                {
                    continue;
                }

                auto const bytes = file.BytesOf(event);

                if (bytes.empty())
                {
                    continue;
                }

                midiapp::EventListRow row{};
                row.Tick = event.Tick;
                row.Track = trackOf(event.TrackIndex);

                auto const byte = [&bytes](size_t index) -> uint32_t
                {
                    return index < bytes.size() ? (bytes[index] & 0x7F) : 0;
                };

                switch (event.Kind)
                {
                case midifile::EventKind::SystemExclusive:
                    row.Kind = midiapp::EventListKind::SystemExclusive;
                    row.TypeText = sysExType;
                    row.Text = snapshot->AddText(Format(words.SysExFormat, bytes.size(), HexBytes(bytes)));
                    break;

                case midifile::EventKind::UniversalPacket:
                {
                    auto const count = (std::min)(bytes.size() / 4, size_t{ 4 });

                    if (count == 0)
                    {
                        continue;
                    }

                    std::memcpy(row.Words.data(), bytes.data(), count * 4);
                    row.WordCount = static_cast<uint8_t>(count);
                    row.Group = midiapp::UmpGroup(row.Words[0]);
                    break;
                }

                case midifile::EventKind::SystemCommon:
                case midifile::EventKind::SystemRealTime:
                    row.Words[0] = 0x10000000u | (static_cast<uint32_t>(bytes[0]) << 16) | (byte(1) << 8) | byte(2);
                    row.WordCount = 1;
                    break;

                default:
                    // A MIDI 1.0 channel message, as the MIDI 1.0 Universal MIDI Packet that
                    // carries it, on group 1.
                    row.Words[0] = 0x20000000u | (static_cast<uint32_t>(bytes[0]) << 16) | (byte(1) << 8) | byte(2);
                    row.WordCount = 1;
                    break;
                }

                if (row.WordCount > 0)
                {
                    row.Kind = midiapp::ClassifyUmp(row.Words[0]);
                    row.Channel = midiapp::UmpChannel(row.Words[0]);
                }

                add(row);
            }

            for (auto const& note : file.Notes)
            {
                if (snapshot->Truncated)
                {
                    break;
                }

                midiapp::EventListRow row{};
                row.Tick = note.StartTick;
                row.Length = note.EndTick >= note.StartTick ? static_cast<int64_t>(note.EndTick - note.StartTick) : 0;
                row.Words[0] = 0x20000000u | (static_cast<uint32_t>(0x90 | (note.Channel & 0x0F)) << 16) |
                    (static_cast<uint32_t>(note.NoteNumber & 0x7F) << 8) | (note.Velocity & 0x7F);
                row.WordCount = 1;
                row.Track = trackOf(note.TrackIndex);
                row.Channel = note.Channel & 0x0F;
                row.Kind = midiapp::EventListKind::Note;
                add(row);
            }

            midiapp::SortEventRows(rows);

            for (auto& row : rows)
            {
                row.Microseconds = file.MicrosecondsAtTick(static_cast<uint32_t>(row.Tick));
            }

            snapshot->BarsText = [sequence](int64_t tick)
            {
                auto const position = sequence->BarPositionAtTick(static_cast<uint32_t>(tick));
                return std::format(L"{}:{}:{:03}", position.Bar, position.Beat, position.TicksIntoBeat);
            };

            return snapshot;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnEventListClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        ShowEventList();
    }

    _Use_decl_annotations_
    void MainWindow::OnEventListShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            if (EventListButton().Visibility() == xaml::Visibility::Visible)
            {
                ShowEventList();
            }
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to open the event list from the keyboard.")
    }

    void MainWindow::ShowEventList() noexcept
    {
        try
        {
            if (m_eventListWindow != nullptr && m_eventListWindow->IsOpen())
            {
                m_eventListWindow->Activate();
                return;
            }

            midiapp::EventListOptions options{};
            options.Owner = WindowHandle();
            options.Settings = &::midiplayer::AppSettings::Current();
            options.IconResourceId = IDI_APPICON;

            auto const weak = get_weak();

            midiapp::EventListCallbacks callbacks{};

            // Only while the file listed is the one loaded to play.
            callbacks.CurrentTick = [weak]() -> std::optional<int64_t>
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_currentSequence == nullptr || strong->m_eventListSequenceId.empty() ||
                    strong->m_eventListSequenceId != strong->m_currentSequenceId)
                {
                    return std::nullopt;
                }

                auto const position = strong->m_engine.Position();

                if (position.State == ::midiplayer::PlaybackState::Empty)
                {
                    return std::nullopt;
                }

                return static_cast<int64_t>(position.Tick);
            };

            callbacks.Jump = [weak](midiapp::EventListRow const& row)
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_currentSequence == nullptr || strong->m_eventListSequenceId != strong->m_currentSequenceId)
                {
                    return;
                }

                strong->m_engine.SeekToMicroseconds(row.Microseconds);
                strong->UpdatePositionDisplay();
            };

            callbacks.Closed = [weak]()
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_dispatcherQueue == nullptr)
                {
                    return;
                }

                // Later: the window is still raising its own Closed event.
                strong->m_dispatcherQueue.TryEnqueue([weak]()
                {
                    if (auto const inner = weak.get(); inner != nullptr && inner->m_eventListWindow != nullptr && !inner->m_eventListWindow->IsOpen())
                    {
                        inner->m_eventListWindow = nullptr;
                        inner->m_eventListSequence = nullptr;
                        inner->m_eventListSequenceId.clear();
                    }
                });
            };

            auto window = std::make_shared<midiapp::EventListWindow>();

            if (!window->Open(options, midiapp::MakeEventListStrings([](std::wstring_view key) { return res::GetString(key); }), std::move(callbacks)))
            {
                return;
            }

            m_eventListWindow = std::move(window);
            m_eventListSequence = nullptr;
            m_eventListSequenceId.clear();

            RefreshEventListAsync();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to show the event list.")
    }

    winrt::fire_and_forget MainWindow::RefreshEventListAsync()
    {
        // Nothing to do, and nothing held, while the window is closed.
        if (m_eventListWindow == nullptr || !m_eventListWindow->IsOpen())
        {
            co_return;
        }

        auto const strong = get_strong();

        try
        {
            auto const current = m_queue.Current();

            if (!current.has_value() || !current.value().IsPlayable())
            {
                m_eventListSequence = nullptr;
                m_eventListSequenceId.clear();
                m_eventListWindow->SetSnapshot(std::make_shared<midiapp::EventListSnapshot>());
                co_return;
            }

            auto const entry = current.value();

            if (entry.Id == m_eventListSequenceId)
            {
                co_return;
            }

            m_eventListSequenceId = entry.Id;
            auto const generation = ++m_eventListGeneration;

            // The file being played is already in memory. Any other is read again, away from
            // the window, the way About reads it.
            std::shared_ptr<midifile::MidiSequence const> sequence =
                m_currentSequence != nullptr && m_currentSequenceId == entry.Id ? m_currentSequence : nullptr;

            if (sequence == nullptr && m_songInfoSequence != nullptr && m_songInfoSequenceId == entry.Id)
            {
                sequence = m_songInfoSequence;
            }

            auto const words = ReadWords();
            auto const path = entry.FilePath;
            std::shared_ptr<midiapp::EventListSnapshot> snapshot{};

            co_await ::midiplayer::RunOnBackgroundAsync([&]()
            {
                if (sequence == nullptr)
                {
                    auto read = std::make_shared<midifile::MidiSequence>();

                    if (midifile::ReadStandardMidiFile(path, *read).Succeeded())
                    {
                        sequence = std::move(read);
                    }
                }

                if (sequence != nullptr)
                {
                    snapshot = BuildRows(sequence, words);
                }
            });

            // Another file was picked while this one was being read.
            if (generation != m_eventListGeneration || m_eventListWindow == nullptr || !m_eventListWindow->IsOpen())
            {
                co_return;
            }

            m_eventListSequence = sequence;
            m_eventListWindow->SetSnapshot(snapshot != nullptr ? snapshot : std::make_shared<midiapp::EventListSnapshot>());
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to fill the event list.")
    }

    void MainWindow::CloseEventList() noexcept
    {
        try
        {
            if (auto const window = std::exchange(m_eventListWindow, nullptr); window != nullptr)
            {
                window->Close();
            }

            m_eventListSequence = nullptr;
            m_eventListSequenceId.clear();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to close the event list.")
    }
}
