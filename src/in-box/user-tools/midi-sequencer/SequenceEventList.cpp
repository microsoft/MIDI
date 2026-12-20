// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequenceEventList.h"
#include "Harmony.h"
#include "Lyrics.h"
#include "LyricStreams.h"
#include "SequenceRender.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <format>
#include <map>
#include <set>
#include <unordered_map>

namespace midisequencer
{
    namespace
    {
        using midiapp::EventListKind;
        using midiapp::EventListRow;

        // A looping clip placed for a very long time stops being listed here; the row limit
        // stops it long before in practice.
        constexpr int64_t MaximumPasses = 1000000;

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

        std::wstring_view Trim(_In_ std::wstring_view text) noexcept
        {
            while (!text.empty() && std::iswspace(text.front()))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && std::iswspace(text.back()))
            {
                text.remove_suffix(1);
            }

            return text;
        }

        std::optional<int64_t> ParseInteger(_In_ std::wstring_view text) noexcept
        {
            text = Trim(text);

            auto negative = false;

            if (!text.empty() && (text.front() == L'-' || text.front() == L'+'))
            {
                negative = text.front() == L'-';
                text.remove_prefix(1);
            }

            if (text.empty() || text.size() > 12)
            {
                return std::nullopt;
            }

            int64_t value{ 0 };

            for (auto const c : text)
            {
                if (c < L'0' || c > L'9')
                {
                    return std::nullopt;
                }

                value = value * 10 + (c - L'0');
            }

            return negative ? -value : value;
        }

        std::optional<double> ParseDecimal(_In_ std::wstring_view text)
        {
            std::wstring value{ Trim(text) };

            if (value.empty() || value.size() > 24)
            {
                return std::nullopt;
            }

            // Either separator, whatever the PC's settings.
            std::replace(value.begin(), value.end(), L',', L'.');

            for (auto const c : value)
            {
                if ((c < L'0' || c > L'9') && c != L'.')
                {
                    return std::nullopt;
                }
            }

            wchar_t* end{ nullptr };
            auto const parsed = std::wcstod(value.c_str(), &end);

            if (end == nullptr || *end != L'\0' || !std::isfinite(parsed))
            {
                return std::nullopt;
            }

            return parsed;
        }

        std::wstring FormatDecimal(_In_ double value)
        {
            auto text = std::format(L"{:.2f}", value);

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

        uint8_t MessageType(_In_ uint32_t word0) noexcept
        {
            return static_cast<uint8_t>(word0 >> 28);
        }

        uint8_t Status(_In_ uint32_t word0) noexcept
        {
            return static_cast<uint8_t>((word0 >> 20) & 0x0F);
        }

        bool IsChannelVoice(_In_ ClipEvent const& event) noexcept
        {
            auto const type = MessageType(event.Words[0]);
            return type == 0x2 || type == 0x4;
        }

        EventListKind LaneKind(_In_ LaneTarget target) noexcept
        {
            switch (target)
            {
            case LaneTarget::PitchBend:
                return EventListKind::PitchBend;

            case LaneTarget::ChannelPressure:
                return EventListKind::Pressure;

            case LaneTarget::Program:
                return EventListKind::Program;

            default:
                return EventListKind::Controller;
            }
        }

        // ---- what an event's fields hold, and changing them ----

        // The fields a channel voice message has besides its time and channel.
        std::vector<EventField> MessageFields(_In_ ClipEvent const& event)
        {
            if (!IsChannelVoice(event))
            {
                return {};
            }

            switch (Status(event.Words[0]))
            {
            case 0xA:
                return { EventField::Note, EventField::Value };

            case 0xB:
                return { EventField::Controller, EventField::Value };

            case 0xC:
                return { EventField::Program };

            case 0xD:
            case 0xE:
                return { EventField::Value };

            default:
                return {};
            }
        }

        bool IsPitchBend(_In_ ClipEvent const& event) noexcept
        {
            return IsChannelVoice(event) && Status(event.Words[0]) == 0xE;
        }

        int64_t ReadMessageField(_In_ ClipEvent const& event, _In_ EventField field) noexcept
        {
            auto const word0 = event.Words[0];
            auto const word1 = event.Words[1];
            auto const midi2 = MessageType(word0) == 0x4;
            auto const status = Status(word0);

            switch (field)
            {
            case EventField::Channel:
                return (word0 >> 16) & 0x0F;

            case EventField::Note:
            case EventField::Controller:
                return (word0 >> 8) & 0x7F;

            case EventField::Program:
                return midi2 ? (word1 >> 24) & 0x7F : (word0 >> 8) & 0x7F;

            case EventField::Value:
                if (status == 0xE)
                {
                    return midi2 ? ScaleDown(word1, 32, 14) : ((word0 & 0x7F) << 7) | ((word0 >> 8) & 0x7F);
                }

                if (status == 0xD)
                {
                    return midi2 ? ScaleDown(word1, 32, 7) : (word0 >> 8) & 0x7F;
                }

                return midi2 ? ScaleDown(word1, 32, 7) : word0 & 0x7F;

            default:
                return 0;
            }
        }

        void WriteMessageField(_Inout_ ClipEvent& event, _In_ EventField field, _In_ uint32_t value) noexcept
        {
            auto& word0 = event.Words[0];
            auto& word1 = event.Words[1];
            auto const midi2 = MessageType(word0) == 0x4;
            auto const status = Status(word0);

            switch (field)
            {
            case EventField::Channel:
                word0 = (word0 & ~0x000F0000u) | ((value & 0x0F) << 16);
                break;

            case EventField::Note:
            case EventField::Controller:
                word0 = (word0 & ~0x00007F00u) | ((value & 0x7F) << 8);
                break;

            case EventField::Program:
                if (midi2)
                {
                    word1 = (word1 & ~0x7F000000u) | ((value & 0x7F) << 24);
                }
                else
                {
                    word0 = (word0 & ~0x00007F00u) | ((value & 0x7F) << 8);
                }
                break;

            case EventField::Value:
                if (status == 0xE)
                {
                    if (midi2)
                    {
                        word1 = ScaleUp(value & 0x3FFF, 14, 32);
                    }
                    else
                    {
                        // Least significant seven bits first.
                        word0 = (word0 & 0xFFFF0000u) | ((value & 0x7F) << 8) | ((value >> 7) & 0x7F);
                    }
                }
                else if (midi2)
                {
                    word1 = ScaleUp(value & 0x7F, 7, 32);
                }
                else if (status == 0xD)
                {
                    word0 = (word0 & ~0x00007F00u) | ((value & 0x7F) << 8);
                }
                else
                {
                    word0 = (word0 & ~0x0000007Fu) | (value & 0x7F);
                }
                break;

            default:
                break;
            }
        }

        // The range a field takes, as it's typed.
        std::pair<int64_t, int64_t> FieldRange(_In_ EventField field, _In_ bool pitchBend) noexcept
        {
            switch (field)
            {
            case EventField::Channel:
                return { 1, 16 };

            case EventField::Velocity:
                return { 1, 127 };

            case EventField::Value:
                return pitchBend ? std::pair<int64_t, int64_t>{ 0, 16383 } : std::pair<int64_t, int64_t>{ 0, 127 };

            case EventField::Length:
                return { 1, SequenceLimits{}.MaximumTick };

            default:
                return { 0, 127 };
            }
        }

        Clip const* SourceClip(_In_ Sequence const& sequence, _In_ EventSource const& source) noexcept
        {
            if (source.Clip >= sequence.Clips.size())
            {
                return nullptr;
            }

            auto const& clip = sequence.Clips[source.Clip];

            // Only notes clips are written down. Pattern and generator clips work theirs out.
            return clip.Kind == ClipKind::Notes ? &clip : nullptr;
        }

        // ---- building ----

        class Builder
        {
        public:
            Builder(_In_ Sequence const& sequence, _In_ EventListWords const& words, _In_ size_t maximumRows) :
                m_sequence(sequence), m_words(words), m_maximumRows(maximumRows)
            {
                for (size_t i = 0; i < sequence.Clips.size(); ++i)
                {
                    m_clipIndexes.emplace(sequence.Clips[i].Id, static_cast<uint32_t>(i));
                }

                auto& snapshot = m_list.Snapshot;
                snapshot.TicksPerQuarterNote = static_cast<uint32_t>(TicksPerQuarterNote);
                snapshot.Note = words.Note;

                m_startupText = snapshot.AddText(words.Startup);
                m_automationType = snapshot.AddText(words.TypeAutomation);
            }

            bool Full() const noexcept
            {
                return m_list.Snapshot.Truncated;
            }

            bool Add(_In_ EventListRow row, _In_ EventSource source)
            {
                auto& snapshot = m_list.Snapshot;

                if (snapshot.Rows.size() >= m_maximumRows)
                {
                    snapshot.Truncated = true;
                    return false;
                }

                row.Source = static_cast<uint32_t>(m_list.Sources.size());
                m_list.Sources.push_back(source);
                snapshot.Rows.push_back(row);
                return true;
            }

            uint16_t AddTrackName(_In_ std::wstring name)
            {
                m_list.Snapshot.TrackNames.push_back(std::move(name));
                return static_cast<uint16_t>(m_list.Snapshot.TrackNames.size() - 1);
            }

            void AddTrack(_In_ Track const& track, _In_ uint16_t trackIndex)
            {
                auto const group = track.Destination.Group;

                for (size_t i = 0; i < track.Startup.size() && !Full(); ++i)
                {
                    auto row = MessageRow(track.Startup[i], 0, trackIndex, group);
                    row.Text = m_startupText;
                    Add(row, EventSource{ EventSourceKind::Startup, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                }

                AddLanes(track.Lanes, UINT32_MAX, 0, INT64_MAX, trackIndex, track);

                for (auto const& placement : track.Timeline)
                {
                    if (Full())
                    {
                        return;
                    }

                    auto const found = m_clipIndexes.find(placement.ClipId);

                    if (found == m_clipIndexes.end())
                    {
                        continue;
                    }

                    auto const& clip = m_sequence.Clips[found->second];

                    if (clip.Kind == ClipKind::Notes)
                    {
                        AddNotesClip(clip, found->second, placement, trackIndex, track);
                    }
                    else
                    {
                        AddGeneratedClip(track, clip, found->second, placement, trackIndex, group);
                    }
                }
            }

            void AddSong(_In_ bool tempoAndHarmony, _In_ std::optional<uint16_t> lyricsTrack)
            {
                auto& snapshot = m_list.Snapshot;

                if (tempoAndHarmony)
                {
                    auto const tempoRow = AddTrackName(m_words.TempoRow);
                    auto const tempoType = snapshot.AddText(m_words.TypeTempo);
                    auto const meterType = snapshot.AddText(m_words.TypeMeter);

                    for (size_t i = 0; i < m_sequence.Tempo.size() && !Full(); ++i)
                    {
                        auto const& point = m_sequence.Tempo[i];

                        EventListRow row{};
                        row.Tick = point.Tick;
                        row.Track = tempoRow;
                        row.Kind = EventListKind::Meta;
                        row.TypeText = tempoType;
                        row.Text = snapshot.AddText(Format(point.RampToNext ? m_words.TempoRampFormat : m_words.TempoFormat, FormatDecimal(point.BeatsPerMinute)));
                        row.Flags = midiapp::EventListRowEditable;
                        Add(row, EventSource{ EventSourceKind::Tempo, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                    }

                    for (size_t i = 0; i < m_sequence.Meter.size() && !Full(); ++i)
                    {
                        auto const& meter = m_sequence.Meter[i];

                        EventListRow row{};
                        row.Tick = meter.Tick;
                        row.Track = tempoRow;
                        row.Kind = EventListKind::Meta;
                        row.TypeText = meterType;
                        row.Text = snapshot.AddText(std::format(L"{}/{}", meter.Numerator, meter.Denominator));
                        Add(row, EventSource{ EventSourceKind::Meter, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                    }

                    if (m_sequence.Harmony.has_value())
                    {
                        AddHarmony(*m_sequence.Harmony);
                    }
                }

                if (lyricsTrack.has_value() && m_sequence.Lyrics.has_value())
                {
                    auto const lyricType = snapshot.AddText(m_words.TypeLyric);
                    auto const& lyrics = *m_sequence.Lyrics;
                    auto const sends = LyricStreamsToSend(m_sequence, lyrics);

                    for (size_t stream = 0; stream < LyricStreamCount(lyrics) && !Full(); ++stream)
                    {
                        // In a song that sends on channels, a stream's words show the channel it uses.
                        std::optional<uint8_t> channel{};
                        for (auto const& send : sends)
                        {
                            if (send.Stream == stream) { channel = send.Channel; }
                        }

                        auto const& syllables = LyricStreamSyllables(lyrics, stream);
                        for (size_t i = 0; i < syllables.size() && !Full(); ++i)
                        {
                            auto const& syllable = syllables[i];
                            EventListRow row{};
                            row.Tick = syllable.Tick;
                            row.Track = lyricsTrack.value();
                            row.Kind = EventListKind::Meta;
                            row.TypeText = lyricType;
                            if (channel) { row.Channel = *channel; }
                            row.Text = snapshot.AddText(syllable.Ruby.empty() ? syllable.Text : syllable.Text + L" (" + syllable.Ruby + L")");
                            Add(row, EventSource{ EventSourceKind::Lyric, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                        }
                    }
                }
            }

            SequenceEventList Finish()
            {
                auto& snapshot = m_list.Snapshot;

                midiapp::SortEventRows(snapshot.Rows);

                TempoMap const tempo{ m_sequence.Tempo };

                for (auto& row : snapshot.Rows)
                {
                    auto const seconds = tempo.SecondsAtTick(row.Tick);
                    row.Microseconds = seconds > 0 ? static_cast<uint64_t>(std::llround(seconds * 1000000.0)) : 0;
                }

                auto meter = m_sequence.Meter;
                snapshot.BarsText = [meter = std::move(meter)](int64_t tick)
                {
                    return FormatBarsBeatsTicks(meter, tick);
                };

                snapshot.LengthText = m_words.LengthText;

                return std::move(m_list);
            }

        private:
            EventListRow MessageRow(_In_ ClipEvent const& event, _In_ int64_t tick, _In_ uint16_t trackIndex, _In_ uint8_t group) const noexcept
            {
                EventListRow row{};
                row.Tick = tick;
                row.Words = event.Words;
                row.WordCount = std::clamp<uint8_t>(event.WordCount, 1, 4);
                row.Track = trackIndex;
                row.Group = group;
                row.Channel = midiapp::UmpChannel(event.Words[0]);
                row.Kind = midiapp::ClassifyUmp(event.Words[0]);
                return row;
            }

            // Points from start to end, on the timeline from offset.
            void AddLanes(
                _In_ std::vector<AutomationLane> const& lanes,
                _In_ uint32_t clipIndex,
                _In_ int64_t offset,
                _In_ int64_t endTick,
                _In_ uint16_t trackIndex,
                _In_ Track const& track)
            {
                auto& snapshot = m_list.Snapshot;

                for (auto const& lane : lanes)
                {
                    auto const name = m_words.LaneName ? m_words.LaneName(lane, track) : lane.Name;
                    auto const bits = LaneResolutionBits(lane.Target, false);

                    for (size_t i = 0; i < lane.Points.size() && !Full(); ++i)
                    {
                        auto const& point = lane.Points[i];
                        auto const tick = offset + point.Tick;

                        if (tick >= endTick)
                        {
                            break;
                        }

                        EventListRow row{};
                        row.Tick = tick;
                        row.Track = trackIndex;
                        row.Group = track.Destination.Group;
                        row.Channel = lane.Channel;
                        row.Kind = LaneKind(lane.Target);
                        row.TypeText = m_automationType;
                        row.Text = snapshot.AddText(Format(m_words.AutomationFormat, name, ScaleDown(point.Value, 32, bits)));
                        Add(row, EventSource{ EventSourceKind::LanePoint, clipIndex, static_cast<uint32_t>(i), offset });
                    }
                }
            }

            void AddNotesClip(
                _In_ Clip const& clip,
                _In_ uint32_t clipIndex,
                _In_ Placement const& placement,
                _In_ uint16_t trackIndex,
                _In_ Track const& track)
            {
                auto const group = track.Destination.Group;
                auto const length = placement.Length > 0 ? placement.Length : clip.Length;

                if (length <= 0 || clip.Length <= 0)
                {
                    return;
                }

                auto const end = placement.Tick + length;
                auto const passes = clip.Loop ? std::min<int64_t>((length + clip.Length - 1) / clip.Length, MaximumPasses) : 1;

                for (int64_t pass = 0; pass < passes && !Full(); ++pass)
                {
                    auto const offset = placement.Tick + pass * clip.Length;

                    // Like playback: a note stops where the pass or the placement ends.
                    auto const passEnd = std::min(end, offset + clip.Length);

                    for (size_t i = 0; i < clip.Notes.size() && !Full(); ++i)
                    {
                        auto const& note = clip.Notes[i];
                        auto const start = offset + note.Tick;

                        if (note.Tick >= clip.Length || start >= passEnd)
                        {
                            break;
                        }

                        EventListRow row{};
                        row.Tick = start;
                        row.Length = std::min(note.Length, passEnd - start);
                        BuildNoteOn(note, group, row.Words.data());
                        row.WordCount = 2;
                        row.Track = trackIndex;
                        row.Group = group;
                        row.Channel = note.Channel;
                        row.Kind = EventListKind::Note;
                        row.Flags = midiapp::EventListRowEditable;
                        Add(row, EventSource{ EventSourceKind::Note, clipIndex, static_cast<uint32_t>(i), offset });
                    }

                    for (size_t i = 0; i < clip.Events.size() && !Full(); ++i)
                    {
                        auto const& event = clip.Events[i];
                        auto const start = offset + event.Tick;

                        if (event.Tick >= clip.Length || start >= passEnd)
                        {
                            break;
                        }

                        auto row = MessageRow(event, start, trackIndex, group);
                        row.Flags = midiapp::EventListRowEditable;
                        Add(row, EventSource{ EventSourceKind::ClipEvent, clipIndex, static_cast<uint32_t>(i), offset });
                    }

                    AddLanes(clip.Lanes, clipIndex, offset, passEnd, trackIndex, track);
                }
            }

            // What a pattern or generator plays, from the same render playback and export use.
            void AddGeneratedClip(
                _In_ Track const& track,
                _In_ Clip const& clip,
                _In_ uint32_t clipIndex,
                _In_ Placement const& placement,
                _In_ uint16_t trackIndex,
                _In_ uint8_t group)
            {
                auto const length = placement.Length > 0 ? placement.Length : clip.Length;

                if (length <= 0)
                {
                    return;
                }

                // The track with nothing on it but this placement: no start-up messages and no
                // track lanes, which are listed on their own.
                Track alone{};
                alone.Id = track.Id;
                alone.Name = track.Name;
                alone.Source = track.Source;
                alone.Destination = track.Destination;
                alone.Timeline.push_back(placement);

                auto const room = m_maximumRows > m_list.Snapshot.Rows.size() ? m_maximumRows - m_list.Snapshot.Rows.size() : 0;

                RenderOptions options{};
                options.Lanes = false;
                options.MaximumMessages = std::min(MaximumRenderedMessages, room * 2 + 16);

                std::vector<RenderedMessage> messages{};

                // A tick past the end, for the note offs of notes cut at the end.
                RenderTrack(m_sequence, alone, placement.Tick, placement.Tick + length + 1, messages, options);

                // Note on and note off pairs become one row with a length.
                std::map<uint32_t, std::vector<size_t>> sounding{};

                for (auto const& message : messages)
                {
                    if (Full())
                    {
                        break;
                    }

                    auto const key = (message.Words[0] >> 8) & 0x0FFF;

                    if (message.Kind == RenderedKind::NoteOff)
                    {
                        auto found = sounding.find(key);

                        if (found != sounding.end() && !found->second.empty())
                        {
                            auto& row = m_list.Snapshot.Rows[found->second.front()];
                            row.Length = std::max<int64_t>(0, message.Tick - row.Tick);
                            found->second.erase(found->second.begin());
                        }

                        continue;
                    }

                    EventListRow row{};
                    row.Tick = message.Tick;
                    row.Words = message.Words;
                    row.WordCount = std::clamp<uint8_t>(message.WordCount, 1, 4);
                    row.Track = trackIndex;
                    row.Group = group;
                    row.Channel = midiapp::UmpChannel(message.Words[0]);
                    row.Kind = midiapp::ClassifyUmp(message.Words[0]);
                    row.Flags = midiapp::EventListRowGenerated;

                    if (message.Kind == RenderedKind::NoteOn)
                    {
                        row.Length = 0;
                    }

                    if (Add(row, EventSource{ EventSourceKind::Generated, clipIndex, 0, placement.Tick }) && message.Kind == RenderedKind::NoteOn)
                    {
                        sounding[key].push_back(m_list.Snapshot.Rows.size() - 1);
                    }
                }

                // A note still sounding at the end stops there.
                for (auto const& [key, rows] : sounding)
                {
                    for (auto const index : rows)
                    {
                        auto& row = m_list.Snapshot.Rows[index];
                        row.Length = std::max<int64_t>(0, placement.Tick + length - row.Tick);
                    }
                }

                AddLanes(clip.Lanes, clipIndex, placement.Tick, placement.Tick + length, trackIndex, track);
            }

            void AddHarmony(_In_ HarmonyTrack const& harmony)
            {
                auto& snapshot = m_list.Snapshot;
                auto const harmonyRow = AddTrackName(m_words.HarmonyRow);
                auto const keyType = snapshot.AddText(m_words.TypeKey);
                auto const chordType = snapshot.AddText(m_words.TypeChord);

                for (size_t i = 0; i < harmony.Keys.size() && !Full(); ++i)
                {
                    EventListRow row{};
                    row.Tick = harmony.Keys[i].Tick;
                    row.Track = harmonyRow;
                    row.Kind = EventListKind::Meta;
                    row.TypeText = keyType;
                    row.Text = snapshot.AddText(m_words.KeyName ? m_words.KeyName(harmony.Keys[i]) : std::wstring{});
                    Add(row, EventSource{ EventSourceKind::Key, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                }

                for (size_t i = 0; i < harmony.Chords.size() && !Full(); ++i)
                {
                    auto const& chord = harmony.Chords[i];

                    // Spelled in the key it's in.
                    KeyChange const* key{ nullptr };

                    for (auto const& candidate : harmony.Keys)
                    {
                        if (candidate.Tick > chord.Tick)
                        {
                            break;
                        }

                        key = &candidate;
                    }

                    EventListRow row{};
                    row.Tick = chord.Tick;
                    row.Length = chord.Length;
                    row.Track = harmonyRow;
                    row.Kind = EventListKind::Meta;
                    row.TypeText = chordType;
                    row.Text = snapshot.AddText(ChordName(chord, key));
                    Add(row, EventSource{ EventSourceKind::Chord, UINT32_MAX, static_cast<uint32_t>(i), 0 });
                }
            }

            Sequence const& m_sequence;
            EventListWords const& m_words;
            size_t m_maximumRows{ 0 };
            std::unordered_map<std::wstring, uint32_t> m_clipIndexes{};
            SequenceEventList m_list{};
            uint32_t m_startupText{ midiapp::EventListNoText };
            uint32_t m_automationType{ midiapp::EventListNoText };
        };

        ClipEvent const* SourceEvent(_In_ Sequence const& sequence, _In_ EventSource const& source) noexcept
        {
            auto const clip = SourceClip(sequence, source);
            return clip != nullptr && source.Item < clip->Events.size() ? &clip->Events[source.Item] : nullptr;
        }

        Note const* SourceNote(_In_ Sequence const& sequence, _In_ EventSource const& source) noexcept
        {
            auto const clip = SourceClip(sequence, source);
            return clip != nullptr && source.Item < clip->Notes.size() ? &clip->Notes[source.Item] : nullptr;
        }

        // A time typed for an event in a clip, as a tick in the clip.
        std::optional<int64_t> ClipTick(
            _In_ Sequence const& sequence,
            _In_ Clip const& clip,
            _In_ EventSource const& source,
            _In_ std::wstring const& text,
            _Out_ EventEditProblem& problem)
        {
            problem = EventEditProblem::None;

            auto const tick = ParseBarsBeatsTicks(sequence.Meter, text);

            if (!tick.has_value())
            {
                problem = EventEditProblem::NotANumber;
                return std::nullopt;
            }

            auto const local = tick.value() - source.Offset;

            if (local < 0 || local >= clip.Length)
            {
                problem = EventEditProblem::OutsideClip;
                return std::nullopt;
            }

            return local;
        }
    }

    _Use_decl_annotations_
    std::wstring FormatBarsBeatsTicks(std::vector<MeterChange> const& meter, int64_t tick)
    {
        auto const position = BarPositionAtTick(meter, tick);
        return std::format(L"{}:{}:{:03}", position.Bar, position.Beat, position.TicksIntoBeat);
    }

    _Use_decl_annotations_
    std::optional<int64_t> ParseBarsBeatsTicks(std::vector<MeterChange> const& meter, std::wstring_view text)
    {
        std::vector<int64_t> parts{};
        std::wstring_view rest{ Trim(text) };

        while (parts.size() < 4)
        {
            auto const separator = rest.find_first_of(L":.");
            auto const part = ParseInteger(rest.substr(0, separator));

            if (!part.has_value())
            {
                return std::nullopt;
            }

            parts.push_back(part.value());

            if (separator == std::wstring_view::npos)
            {
                break;
            }

            rest.remove_prefix(separator + 1);
        }

        if (parts.empty() || parts.size() > 3)
        {
            return std::nullopt;
        }

        auto const bar = parts[0];
        auto const beat = parts.size() > 1 ? parts[1] : 1;
        auto const ticks = parts.size() > 2 ? parts[2] : 0;

        if (bar < 1 || bar > 1000000 || beat < 1 || ticks < 0)
        {
            return std::nullopt;
        }

        auto const barTick = TickAtBar(meter, bar);
        auto const& barMeter = MeterAtTick(meter, barTick);
        auto const ticksPerBeat = TicksPerBeat(barMeter);
        auto const beatsPerBar = ticksPerBeat > 0 ? TicksPerBar(barMeter) / ticksPerBeat : 0;

        if (beat > beatsPerBar || ticks >= ticksPerBeat)
        {
            return std::nullopt;
        }

        return barTick + (beat - 1) * ticksPerBeat + ticks;
    }

    _Use_decl_annotations_
    SequenceEventList BuildEventList(
        Sequence const& sequence,
        std::vector<std::wstring> const& trackIds,
        EventListWords const& words,
        size_t maximumRows)
    {
        Builder builder{ sequence, words, maximumRows };

        auto const wholeSong = trackIds.empty();
        std::set<std::wstring_view> const chosen{ trackIds.begin(), trackIds.end() };

        // A track is in when it's chosen or a folder it's in is.
        std::vector<bool> included{};
        std::vector<std::pair<Track const*, uint16_t>> tracks{};
        std::optional<uint16_t> lyricsTrack{};

        ForEachTrack(sequence, [&](Track const& track, size_t depth)
        {
            included.resize(depth + 1);
            included[depth] = wholeSong || chosen.contains(track.Id) || (depth > 0 && included[depth - 1]);

            if (!track.IsFolder && included[depth])
            {
                auto const index = builder.AddTrackName(track.Name);
                tracks.emplace_back(&track, index);

                if (sequence.Lyrics.has_value() && sequence.Lyrics->TrackId == track.Id)
                {
                    lyricsTrack = index;
                }
            }

            return true;
        });

        for (auto const& [track, index] : tracks)
        {
            if (builder.Full())
            {
                break;
            }

            builder.AddTrack(*track, index);
        }

        // Lyrics with no track to sing them belong to the song.
        if (wholeSong && !lyricsTrack.has_value() && sequence.Lyrics.has_value() && !sequence.Lyrics->Syllables.empty())
        {
            lyricsTrack = builder.AddTrackName(words.LyricsRow);
        }

        builder.AddSong(wholeSong, lyricsTrack);

        return builder.Finish();
    }

    _Use_decl_annotations_
    std::vector<EventFieldText> EditableEventFields(Sequence const& sequence, EventSource const& source)
    {
        std::vector<EventFieldText> fields{};

        switch (source.Kind)
        {
        case EventSourceKind::Note:
            if (auto const note = SourceNote(sequence, source))
            {
                fields.push_back({ EventField::Time, FormatBarsBeatsTicks(sequence.Meter, source.Offset + note->Tick) });
                fields.push_back({ EventField::Channel, std::to_wstring(note->Channel + 1) });
                fields.push_back({ EventField::Note, std::to_wstring(note->Number) });
                fields.push_back({ EventField::Velocity, std::to_wstring(ScaleDown(note->Velocity, 16, 7)) });
                fields.push_back({ EventField::Length, std::to_wstring(note->Length) });
            }
            break;

        case EventSourceKind::ClipEvent:
            if (auto const event = SourceEvent(sequence, source))
            {
                fields.push_back({ EventField::Time, FormatBarsBeatsTicks(sequence.Meter, source.Offset + event->Tick) });

                if (IsChannelVoice(*event))
                {
                    fields.push_back({ EventField::Channel, std::to_wstring(ReadMessageField(*event, EventField::Channel) + 1) });

                    for (auto const field : MessageFields(*event))
                    {
                        fields.push_back({ field, std::to_wstring(ReadMessageField(*event, field)) });
                    }
                }
            }
            break;

        case EventSourceKind::Tempo:
            if (source.Item < sequence.Tempo.size())
            {
                fields.push_back({ EventField::Tempo, FormatDecimal(sequence.Tempo[source.Item].BeatsPerMinute) });
            }
            break;

        default:
            break;
        }

        return fields;
    }

    _Use_decl_annotations_
    EventEditResult EditEvent(Sequence const& sequence, EventSource const& source, std::vector<EventFieldText> const& values)
    {
        EventEditResult result{};

        auto const allowed = EditableEventFields(sequence, source);

        if (allowed.empty())
        {
            result.Problem = source.Kind == EventSourceKind::Note || source.Kind == EventSourceKind::ClipEvent || source.Kind == EventSourceKind::Tempo
                ? EventEditProblem::Gone
                : EventEditProblem::ReadOnly;
            return result;
        }

        auto const fail = [&result](EventEditProblem problem, EventField field)
        {
            result.Problem = problem;
            result.Field = field;
            result.Changes.clear();
            return std::move(result);
        };

        for (auto const& value : values)
        {
            if (std::none_of(allowed.begin(), allowed.end(), [&value](EventFieldText const& field) { return field.Field == value.Field; }))
            {
                return fail(EventEditProblem::ReadOnly, value.Field);
            }
        }

        if (source.Kind == EventSourceKind::Tempo)
        {
            auto after = sequence.Tempo;
            auto& point = after[source.Item];

            for (auto const& value : values)
            {
                auto const bpm = ParseDecimal(value.Text);

                if (!bpm.has_value())
                {
                    return fail(EventEditProblem::NotANumber, value.Field);
                }

                if (bpm.value() < MinimumBeatsPerMinute || bpm.value() > MaximumBeatsPerMinute)
                {
                    return fail(EventEditProblem::OutOfRange, value.Field);
                }

                point.BeatsPerMinute = bpm.value();
            }

            if (after == sequence.Tempo)
            {
                return fail(EventEditProblem::NothingChanged, EventField::Tempo);
            }

            result.Tick = point.Tick;
            result.Changes.push_back(MakeTempoChange(sequence.Tempo, std::move(after)));
            return result;
        }

        auto const& clip = *SourceClip(sequence, source);

        if (source.Kind == EventSourceKind::Note)
        {
            auto const& before = clip.Notes[source.Item];
            auto note = before;

            for (auto const& value : values)
            {
                if (value.Field == EventField::Time)
                {
                    EventEditProblem problem{};
                    auto const tick = ClipTick(sequence, clip, source, value.Text, problem);

                    if (!tick.has_value())
                    {
                        return fail(problem, value.Field);
                    }

                    // A strummed note keeps its strum: the time typed is where it sounds.
                    note.Tick = tick.value();
                    continue;
                }

                auto const number = ParseInteger(value.Text);

                if (!number.has_value())
                {
                    return fail(EventEditProblem::NotANumber, value.Field);
                }

                auto const [low, high] = FieldRange(value.Field, false);

                if (number.value() < low || number.value() > high)
                {
                    return fail(EventEditProblem::OutOfRange, value.Field);
                }

                switch (value.Field)
                {
                case EventField::Channel:
                    note.Channel = static_cast<uint8_t>(number.value() - 1);
                    break;

                case EventField::Note:
                    note.Number = static_cast<uint8_t>(number.value());
                    break;

                case EventField::Velocity:
                    // Typed at 7 bits. The same number keeps the note's full 16 bit velocity.
                    if (number.value() != static_cast<int64_t>(ScaleDown(before.Velocity, 16, 7)))
                    {
                        note.Velocity = static_cast<uint16_t>(ScaleUp(static_cast<uint32_t>(number.value()), 7, 16));
                    }
                    break;

                case EventField::Length:
                    note.Length = number.value();
                    break;

                default:
                    break;
                }
            }

            if (note == before)
            {
                return fail(EventEditProblem::NothingChanged, EventField::Time);
            }

            result.Tick = source.Offset + note.Tick;
            result.EditedNote = note;
            result.Changes.push_back(MakeNoteChange(clip.Id, { before }, { note }));
            return result;
        }

        // A message in a notes clip.
        auto events = clip.Events;
        auto event = events[source.Item];
        auto const pitchBend = IsPitchBend(event);

        for (auto const& value : values)
        {
            if (value.Field == EventField::Time)
            {
                EventEditProblem problem{};
                auto const tick = ClipTick(sequence, clip, source, value.Text, problem);

                if (!tick.has_value())
                {
                    return fail(problem, value.Field);
                }

                event.Tick = tick.value();
                continue;
            }

            auto const number = ParseInteger(value.Text);

            if (!number.has_value())
            {
                return fail(EventEditProblem::NotANumber, value.Field);
            }

            auto const [low, high] = FieldRange(value.Field, pitchBend);

            if (number.value() < low || number.value() > high)
            {
                return fail(EventEditProblem::OutOfRange, value.Field);
            }

            // The same number keeps a MIDI 2.0 value's full resolution.
            if (number.value() == ReadMessageField(event, value.Field) + (value.Field == EventField::Channel ? 1 : 0))
            {
                continue;
            }

            auto const stored = value.Field == EventField::Channel ? number.value() - 1 : number.value();
            WriteMessageField(event, value.Field, static_cast<uint32_t>(stored));
        }

        if (event == events[source.Item])
        {
            return fail(EventEditProblem::NothingChanged, EventField::Time);
        }

        // Moved, it goes after anything already at its new tick, as a new message would.
        events.erase(events.begin() + source.Item);
        auto const at = std::upper_bound(events.begin(), events.end(), event.Tick, [](int64_t tick, ClipEvent const& other)
        {
            return tick < other.Tick;
        });
        events.insert(at, event);

        result.Tick = source.Offset + event.Tick;
        result.EditedEvent = event;
        result.Changes.push_back(MakeClipEventsChange(clip.Id, clip.Events, std::move(events)));
        return result;
    }

    _Use_decl_annotations_
    std::optional<size_t> FindEditedEventRow(Sequence const& sequence, SequenceEventList const& list, EventSource const& source, EventEditResult const& result) noexcept
    {
        auto const& rows = list.Snapshot.Rows;

        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].Tick != result.Tick || rows[i].Source >= list.Sources.size())
            {
                continue;
            }

            auto const& candidate = list.Sources[rows[i].Source];

            if (candidate.Kind != source.Kind || candidate.Clip != source.Clip)
            {
                continue;
            }

            switch (source.Kind)
            {
            case EventSourceKind::Note:
                if (candidate.Clip < sequence.Clips.size() && candidate.Item < sequence.Clips[candidate.Clip].Notes.size() &&
                    sequence.Clips[candidate.Clip].Notes[candidate.Item] == result.EditedNote)
                {
                    return i;
                }
                break;

            case EventSourceKind::ClipEvent:
                if (candidate.Clip < sequence.Clips.size() && candidate.Item < sequence.Clips[candidate.Clip].Events.size() &&
                    sequence.Clips[candidate.Clip].Events[candidate.Item] == result.EditedEvent)
                {
                    return i;
                }
                break;

            case EventSourceKind::Tempo:
                if (candidate.Item == source.Item)
                {
                    return i;
                }
                break;

            default:
                break;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    EventDeleteResult DeleteEvents(Sequence const& sequence, std::vector<EventSource> const& sources)
    {
        EventDeleteResult result{};

        // By clip, each note or message once.
        std::map<uint32_t, std::set<uint32_t>> notes{};
        std::map<uint32_t, std::set<uint32_t>> events{};
        std::set<uint32_t> tempo{};

        for (auto const& source : sources)
        {
            if (source.Kind == EventSourceKind::Note && SourceNote(sequence, source) != nullptr)
            {
                notes[source.Clip].insert(source.Item);
            }
            else if (source.Kind == EventSourceKind::ClipEvent && SourceEvent(sequence, source) != nullptr)
            {
                events[source.Clip].insert(source.Item);
            }
            else if (source.Kind == EventSourceKind::Tempo && source.Item > 0 && source.Item < sequence.Tempo.size())
            {
                // The first tempo is where the song starts, and stays.
                tempo.insert(source.Item);
            }
            else
            {
                ++result.Skipped;
            }
        }

        for (auto const& [clipIndex, items] : notes)
        {
            auto const& clip = sequence.Clips[clipIndex];
            std::vector<Note> removed{};

            for (auto const item : items)
            {
                removed.push_back(clip.Notes[item]);
            }

            result.Deleted += removed.size();
            result.Changes.push_back(MakeNoteChange(clip.Id, std::move(removed), {}));
        }

        for (auto const& [clipIndex, items] : events)
        {
            auto const& clip = sequence.Clips[clipIndex];
            std::vector<ClipEvent> after{};
            after.reserve(clip.Events.size());

            for (uint32_t i = 0; i < clip.Events.size(); ++i)
            {
                if (!items.contains(i))
                {
                    after.push_back(clip.Events[i]);
                }
            }

            result.Deleted += items.size();
            result.Changes.push_back(MakeClipEventsChange(clip.Id, clip.Events, std::move(after)));
        }

        if (!tempo.empty())
        {
            std::vector<TempoPoint> after{};

            for (uint32_t i = 0; i < sequence.Tempo.size(); ++i)
            {
                if (!tempo.contains(i))
                {
                    after.push_back(sequence.Tempo[i]);
                }
            }

            result.Deleted += tempo.size();
            result.Changes.push_back(MakeTempoChange(sequence.Tempo, std::move(after)));
        }

        return result;
    }
}
