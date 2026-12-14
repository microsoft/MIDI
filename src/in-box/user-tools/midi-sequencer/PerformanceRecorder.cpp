// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceRecorder.h"

#include "Harmony.h"
#include "Lyrics.h"
#include "LyricStreams.h"
#include "MessageTranslation.h"
#include "Midi2ProtocolUpgrade.h"
#include "MidiClipFile.h"

#include "midi_file_sequence.h"
#include "midi_file_smf_writer.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <numeric>

namespace midisequencer
{
    // ---------------------------------------------------------------- the tap

    _Use_decl_annotations_
    void PerformanceTap::Add(PerformanceEvent&& event) noexcept
    {
        try
        {
            std::scoped_lock guard{ m_lock };

            auto const always = event.Kind == PerformanceEventKind::Start || event.Kind == PerformanceEventKind::Stop;

            if (!always && m_events.size() >= MaximumWaiting)
            {
                ++m_dropped;
                return;
            }

            m_events.push_back(std::move(event));
        }
        catch (...)
        {
            // Out of memory: this one is lost, and playback carries on.
        }
    }

    std::vector<PerformanceEvent> PerformanceTap::Take()
    {
        std::vector<PerformanceEvent> taken{};

        std::scoped_lock guard{ m_lock };
        taken.swap(m_events);
        return taken;
    }

    uint64_t PerformanceTap::Dropped() const noexcept
    {
        std::scoped_lock guard{ m_lock };
        return m_dropped;
    }

    // ---------------------------------------------------------------- the working file

    namespace
    {
        // "SEQPERF" and a version. Records follow: a type byte, a 32-bit length, then that many bytes.
        constexpr std::array<uint8_t, 8> WorkingMagic{ 'S', 'E', 'Q', 'P', 'E', 'R', 'F', 1 };

        enum class WorkingRecord : uint8_t
        {
            Header = 1,
            Track = 2,
            Message = 3,
            Event = 4,
            End = 5,
        };

        class ByteWriter
        {
        public:
            explicit ByteWriter(_Inout_ std::vector<uint8_t>& bytes) : m_bytes(bytes) {}

            void U8(_In_ uint8_t value) { m_bytes.push_back(value); }

            void U16(_In_ uint16_t value)
            {
                U8(static_cast<uint8_t>(value));
                U8(static_cast<uint8_t>(value >> 8));
            }

            void U32(_In_ uint32_t value)
            {
                for (int i = 0; i < 4; ++i)
                {
                    U8(static_cast<uint8_t>(value >> (8 * i)));
                }
            }

            void U64(_In_ uint64_t value)
            {
                for (int i = 0; i < 8; ++i)
                {
                    U8(static_cast<uint8_t>(value >> (8 * i)));
                }
            }

            void Text(_In_ std::wstring const& text)
            {
                auto const count = std::min(text.size(), MaximumPerformanceText);
                U32(static_cast<uint32_t>(count));

                for (size_t i = 0; i < count; ++i)
                {
                    U16(static_cast<uint16_t>(text[i]));
                }
            }

            // A record: its type and length, then what Fill writes.
            template <typename TFill>
            void Record(_In_ WorkingRecord type, _In_ TFill&& fill)
            {
                U8(static_cast<uint8_t>(type));
                auto const lengthAt = m_bytes.size();
                U32(0);
                auto const start = m_bytes.size();
                fill(*this);

                auto const length = static_cast<uint32_t>(m_bytes.size() - start);

                for (int i = 0; i < 4; ++i)
                {
                    m_bytes[lengthAt + i] = static_cast<uint8_t>(length >> (8 * i));
                }
            }

        private:
            std::vector<uint8_t>& m_bytes;
        };

        // Reads within one record. Reading past its end sets Failed and gives zeros.
        class ByteReader
        {
        public:
            explicit ByteReader(_In_ std::span<uint8_t const> bytes) : m_bytes(bytes) {}

            bool Failed() const noexcept { return m_failed; }

            uint8_t U8() noexcept
            {
                if (m_at >= m_bytes.size())
                {
                    m_failed = true;
                    return 0;
                }

                return m_bytes[m_at++];
            }

            uint16_t U16() noexcept
            {
                auto const low = U8();
                return static_cast<uint16_t>(low | (static_cast<uint16_t>(U8()) << 8));
            }

            uint32_t U32() noexcept
            {
                uint32_t value{ 0 };

                for (int i = 0; i < 4; ++i)
                {
                    value |= static_cast<uint32_t>(U8()) << (8 * i);
                }

                return value;
            }

            uint64_t U64() noexcept
            {
                uint64_t value{ 0 };

                for (int i = 0; i < 8; ++i)
                {
                    value |= static_cast<uint64_t>(U8()) << (8 * i);
                }

                return value;
            }

            std::wstring Text()
            {
                auto const count = U32();

                if (count > MaximumPerformanceText || count * 2ull > m_bytes.size() - std::min(m_at, m_bytes.size()))
                {
                    m_failed = true;
                    return {};
                }

                std::wstring text(count, L'\0');

                for (auto& ch : text)
                {
                    ch = static_cast<wchar_t>(U16());
                }

                return text;
            }

        private:
            std::span<uint8_t const> m_bytes{};
            size_t m_at{ 0 };
            bool m_failed{ false };
        };

        bool IsValidMeter(_In_ MeterChange const& meter) noexcept
        {
            return meter.Numerator >= 1 && meter.Numerator <= 32 && meter.Denominator >= 1 && meter.Denominator <= 32 && std::has_single_bit(static_cast<unsigned>(meter.Denominator));
        }

        void WriteEvent(_Inout_ ByteWriter& writer, _In_ PerformanceEvent const& event)
        {
            writer.U8(static_cast<uint8_t>(event.Kind));
            writer.U64(event.Timestamp);

            switch (event.Kind)
            {
            case PerformanceEventKind::Tempo:
                writer.U64(std::bit_cast<uint64_t>(event.BeatsPerMinute));
                break;

            case PerformanceEventKind::Meter:
                writer.U8(event.Meter.Numerator);
                writer.U8(event.Meter.Denominator);
                break;

            case PerformanceEventKind::Key:
                writer.U8(event.Key.Root);
                writer.U8(static_cast<uint8_t>(event.Key.Scale));
                break;

            case PerformanceEventKind::Marker:
                writer.U8(static_cast<uint8_t>(event.Marker));
                writer.U32(static_cast<uint32_t>(event.Amount));
                writer.Text(event.Text);
                break;

            default:
                break;
            }
        }

        // Nothing when the event isn't one a recording keeps, or makes no sense.
        std::optional<PerformanceEvent> ReadEvent(_Inout_ ByteReader& reader)
        {
            PerformanceEvent event{};
            auto const kind = reader.U8();
            event.Timestamp = reader.U64();

            switch (static_cast<PerformanceEventKind>(kind))
            {
            case PerformanceEventKind::Tempo:
            {
                event.Kind = PerformanceEventKind::Tempo;
                event.BeatsPerMinute = std::bit_cast<double>(reader.U64());

                if (!std::isfinite(event.BeatsPerMinute))
                {
                    return std::nullopt;
                }

                event.BeatsPerMinute = std::clamp(event.BeatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
                break;
            }

            case PerformanceEventKind::Meter:
                event.Kind = PerformanceEventKind::Meter;
                event.Meter.Numerator = reader.U8();
                event.Meter.Denominator = reader.U8();

                if (!IsValidMeter(event.Meter))
                {
                    return std::nullopt;
                }
                break;

            case PerformanceEventKind::Key:
            {
                event.Kind = PerformanceEventKind::Key;
                event.Key.Root = static_cast<uint8_t>(reader.U8() % 12);
                auto const scale = reader.U8();
                event.Key.Scale = scale < midiapp::ScaleKindCount ? static_cast<ScaleKind>(scale) : ScaleKind::Major;
                break;
            }

            case PerformanceEventKind::Marker:
            {
                event.Kind = PerformanceEventKind::Marker;
                auto const marker = reader.U8();
                event.Marker = marker <= static_cast<uint8_t>(PerformanceMarkerKind::State) ? static_cast<PerformanceMarkerKind>(marker) : PerformanceMarkerKind::Text;
                event.Amount = static_cast<int32_t>(reader.U32());
                event.Text = reader.Text();
                break;
            }

            default:
                return std::nullopt;
            }

            if (reader.Failed())
            {
                return std::nullopt;
            }

            return event;
        }
    }

    _Use_decl_annotations_
    void PerformanceRecorder::Begin(PerformanceRecording header)
    {
        m_data = std::move(header);
        m_data.Tracks.clear();
        m_data.Messages.clear();
        m_data.Events.clear();
        m_data.StopTimestamp.reset();
        m_data.TicksPerSecond = std::max<uint64_t>(1, m_data.TicksPerSecond);

        m_trackIndex.clear();
        m_recording = true;
        m_begun = true;
        m_skipped = 0;
        m_headerWritten = false;
        m_tracksWritten = 0;
        m_messagesWritten = 0;
        m_eventsWritten = 0;
        m_endWritten = false;
    }

    _Use_decl_annotations_
    bool PerformanceRecorder::HasTrack(std::wstring const& id) const noexcept
    {
        return m_trackIndex.contains(id);
    }

    _Use_decl_annotations_
    void PerformanceRecorder::AddTrack(PerformanceTrack const& track)
    {
        if (auto const found = m_trackIndex.find(track.Id); found != m_trackIndex.end())
        {
            return;
        }

        if (m_data.Tracks.size() >= MaximumPerformanceTracks)
        {
            return;
        }

        auto const index = static_cast<uint32_t>(m_data.Tracks.size());
        m_data.Tracks.push_back(track);
        m_trackIndex.emplace(track.Id, index);
    }

    _Use_decl_annotations_
    uint32_t PerformanceRecorder::TrackIndex(std::wstring const& id)
    {
        if (auto const found = m_trackIndex.find(id); found != m_trackIndex.end())
        {
            return found->second;
        }

        AddTrack(PerformanceTrack{ id, id, {} });

        auto const found = m_trackIndex.find(id);
        return found != m_trackIndex.end() ? found->second : UINT32_MAX;
    }

    _Use_decl_annotations_
    void PerformanceRecorder::Add(PerformanceEvent const& event)
    {
        if (!m_recording)
        {
            return;
        }

        switch (event.Kind)
        {
        case PerformanceEventKind::Message:
        {
            if (event.WordCount == 0 || event.WordCount > 4)
            {
                return;
            }

            if (m_data.Messages.size() >= MaximumPerformanceMessages)
            {
                ++m_skipped;
                return;
            }

            auto const track = TrackIndex(event.TrackId);

            if (track == UINT32_MAX)
            {
                ++m_skipped;
                return;
            }

            m_data.Messages.push_back(PerformanceMessage{ event.Timestamp, track, event.WordCount, event.Words });
            break;
        }

        case PerformanceEventKind::Tempo:
        case PerformanceEventKind::Meter:
        case PerformanceEventKind::Key:
        case PerformanceEventKind::Marker:
            if (m_data.Events.size() < MaximumPerformanceEvents)
            {
                auto kept = event;
                kept.TrackId.clear();

                if (kept.Text.size() > MaximumPerformanceText)
                {
                    kept.Text.resize(MaximumPerformanceText);
                }

                m_data.Events.push_back(std::move(kept));
            }
            break;

        default:
            break;
        }
    }

    _Use_decl_annotations_
    void PerformanceRecorder::End(uint64_t stopTimestamp)
    {
        if (!m_recording)
        {
            return;
        }

        m_data.StopTimestamp = std::max(stopTimestamp, m_data.StartTimestamp);
        m_recording = false;
    }

    PerformanceRecording PerformanceRecorder::Take()
    {
        auto taken = std::move(m_data);
        m_data = PerformanceRecording{};
        m_trackIndex.clear();
        m_recording = false;
        m_begun = false;
        m_headerWritten = false;
        m_tracksWritten = 0;
        m_messagesWritten = 0;
        m_eventsWritten = 0;
        m_endWritten = false;
        return taken;
    }

    std::vector<uint8_t> PerformanceRecorder::TakeWorkingBytes()
    {
        std::vector<uint8_t> bytes{};
        ByteWriter writer{ bytes };

        if (!m_headerWritten)
        {
            if (!m_begun)
            {
                return bytes;
            }

            bytes.insert(bytes.end(), WorkingMagic.begin(), WorkingMagic.end());

            writer.Record(WorkingRecord::Header, [this](ByteWriter& out)
            {
                out.U8(static_cast<uint8_t>(m_data.Format));
                out.U64(m_data.TicksPerSecond);
                out.U64(m_data.StartTimestamp);
                out.U16(m_data.StartedAt.Year);
                out.U16(m_data.StartedAt.Month);
                out.U16(m_data.StartedAt.Day);
                out.U16(m_data.StartedAt.Hour);
                out.U16(m_data.StartedAt.Minute);
                out.U16(m_data.StartedAt.Second);
                out.Text(m_data.SequenceName);
            });

            m_headerWritten = true;
        }

        for (; m_tracksWritten < m_data.Tracks.size(); ++m_tracksWritten)
        {
            auto const& track = m_data.Tracks[m_tracksWritten];

            writer.Record(WorkingRecord::Track, [&track](ByteWriter& out)
            {
                out.Text(track.Id);
                out.Text(track.Name);
                out.Text(track.DeviceName);
            });
        }

        for (; m_messagesWritten < m_data.Messages.size(); ++m_messagesWritten)
        {
            auto const& message = m_data.Messages[m_messagesWritten];

            writer.Record(WorkingRecord::Message, [&message](ByteWriter& out)
            {
                out.U64(message.Timestamp);
                out.U32(message.Track);
                out.U8(message.WordCount);

                for (uint8_t i = 0; i < message.WordCount && i < 4; ++i)
                {
                    out.U32(message.Words[i]);
                }
            });
        }

        for (; m_eventsWritten < m_data.Events.size(); ++m_eventsWritten)
        {
            auto const& event = m_data.Events[m_eventsWritten];
            writer.Record(WorkingRecord::Event, [&event](ByteWriter& out) { WriteEvent(out, event); });
        }

        if (m_data.StopTimestamp.has_value() && !m_endWritten)
        {
            auto const stop = *m_data.StopTimestamp;
            writer.Record(WorkingRecord::End, [stop](ByteWriter& out) { out.U64(stop); });
            m_endWritten = true;
        }

        return bytes;
    }

    _Use_decl_annotations_
    std::optional<PerformanceRecording> ReadPerformanceWorkingFile(std::span<uint8_t const> bytes)
    {
        if (bytes.size() < WorkingMagic.size() || !std::equal(WorkingMagic.begin(), WorkingMagic.end(), bytes.begin()) ||
            bytes.size() > MaximumPerformanceWorkingFileBytes)
        {
            return std::nullopt;
        }

        PerformanceRecording recording{};
        bool header{ false };
        size_t at = WorkingMagic.size();

        // A record that runs past the end was being written when the app stopped: everything
        // before it is kept.
        while (bytes.size() - at >= 5)
        {
            auto const type = static_cast<WorkingRecord>(bytes[at]);
            auto const length = static_cast<uint32_t>(bytes[at + 1]) | (static_cast<uint32_t>(bytes[at + 2]) << 8) |
                (static_cast<uint32_t>(bytes[at + 3]) << 16) | (static_cast<uint32_t>(bytes[at + 4]) << 24);

            at += 5;

            if (length > bytes.size() - at)
            {
                break;
            }

            ByteReader reader{ bytes.subspan(at, length) };
            at += length;

            if (!header && type != WorkingRecord::Header)
            {
                return std::nullopt;
            }

            switch (type)
            {
            case WorkingRecord::Header:
            {
                if (header)
                {
                    break;
                }

                auto const format = reader.U8();
                recording.Format = format == static_cast<uint8_t>(PerformanceFileFormat::ClipFile) ? PerformanceFileFormat::ClipFile : PerformanceFileFormat::StandardMidiFile;
                recording.TicksPerSecond = reader.U64();
                recording.StartTimestamp = reader.U64();
                recording.StartedAt.Year = reader.U16();
                recording.StartedAt.Month = std::clamp<uint16_t>(reader.U16(), 1, 12);
                recording.StartedAt.Day = std::clamp<uint16_t>(reader.U16(), 1, 31);
                recording.StartedAt.Hour = std::min<uint16_t>(reader.U16(), 23);
                recording.StartedAt.Minute = std::min<uint16_t>(reader.U16(), 59);
                recording.StartedAt.Second = std::min<uint16_t>(reader.U16(), 59);
                recording.SequenceName = reader.Text();

                // A clock that ticks less than once a millisecond, or a gigahertz, isn't one this
                // app has.
                if (reader.Failed() || recording.TicksPerSecond < 1000 || recording.TicksPerSecond > 1000000000ull)
                {
                    return std::nullopt;
                }

                header = true;
                break;
            }

            case WorkingRecord::Track:
            {
                PerformanceTrack track{};
                track.Id = reader.Text();
                track.Name = reader.Text();
                track.DeviceName = reader.Text();

                if (!reader.Failed() && recording.Tracks.size() < MaximumPerformanceTracks)
                {
                    recording.Tracks.push_back(std::move(track));
                }
                break;
            }

            case WorkingRecord::Message:
            {
                PerformanceMessage message{};
                message.Timestamp = reader.U64();
                message.Track = reader.U32();
                message.WordCount = reader.U8();

                if (message.WordCount == 0 || message.WordCount > 4)
                {
                    break;
                }

                for (uint8_t i = 0; i < message.WordCount; ++i)
                {
                    message.Words[i] = reader.U32();
                }

                if (!reader.Failed() && message.Track < recording.Tracks.size() && recording.Messages.size() < MaximumPerformanceMessages)
                {
                    recording.Messages.push_back(message);
                }
                break;
            }

            case WorkingRecord::Event:
                if (auto event = ReadEvent(reader); event.has_value() && recording.Events.size() < MaximumPerformanceEvents)
                {
                    recording.Events.push_back(std::move(*event));
                }
                break;

            case WorkingRecord::End:
            {
                auto const stop = reader.U64();

                if (!reader.Failed())
                {
                    recording.StopTimestamp = std::max(stop, recording.StartTimestamp);
                }
                break;
            }

            default:
                // A record a later version writes.
                break;
            }
        }

        if (!header)
        {
            return std::nullopt;
        }

        return recording;
    }

    // ---------------------------------------------------------------- the timeline

    namespace
    {
        constexpr uint32_t DefaultMicrosecondsPerQuarter = 500000;

        uint32_t MicrosecondsPerQuarter(_In_ double beatsPerMinute) noexcept
        {
            auto const bpm = std::isfinite(beatsPerMinute) ? std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute) : 120.0;
            return static_cast<uint32_t>(std::clamp<long long>(std::llround(60000000.0 / bpm), 1, 0xFFFFFF));
        }

        // A stretch of the file at one tempo. FileTime is when the file reaches Tick, in clock
        // ticks, worked out from the file's own tempo, so rounding a tick never adds up.
        struct TempoSegment
        {
            uint64_t Timestamp{ 0 };
            double FileTime{ 0 };
            int64_t Tick{ 0 };
            uint32_t Microseconds{ DefaultMicrosecondsPerQuarter };
        };

        double FileTicksPerClockTick(_In_ uint32_t microseconds, _In_ uint64_t ticksPerSecond) noexcept
        {
            return static_cast<double>(TicksPerQuarterNote) * 1000000.0 / (static_cast<double>(microseconds) * static_cast<double>(ticksPerSecond));
        }

        bool IsNoteOn(_In_ uint32_t word0) noexcept
        {
            auto const type = word0 >> 28;
            auto const status = (word0 >> 20) & 0x0F;

            // A MIDI 1.0 note on with no velocity is a note off. In MIDI 2.0, no velocity is a velocity.
            return status == 0x9 && (type == 0x4 || (type == 0x2 && (word0 & 0x7F) != 0));
        }

        bool IsNoteOff(_In_ uint32_t word0) noexcept
        {
            auto const type = word0 >> 28;
            auto const status = (word0 >> 20) & 0x0F;

            return (type == 0x2 || type == 0x4) && (status == 0x8 || (type == 0x2 && status == 0x9 && (word0 & 0x7F) == 0));
        }

        uint64_t NoteKey(_In_ uint32_t track, _In_ uint32_t word0) noexcept
        {
            return (static_cast<uint64_t>(track) << 32) | (word0 & 0x0F0F7F00u);
        }

        PerformanceTimedMessage NoteOffFor(_In_ int64_t tick, _In_ uint32_t track, _In_ uint32_t onWord0) noexcept
        {
            PerformanceTimedMessage off{};
            off.Tick = tick;
            off.Track = track;

            auto const type = onWord0 >> 28;
            auto const word0 = (onWord0 & 0xFF0F7F00u) | 0x00800000u;

            if (type == 0x4)
            {
                off.WordCount = 2;
                off.Words[0] = word0;
                off.Words[1] = 0;
            }
            else
            {
                off.WordCount = 1;
                off.Words[0] = word0;
            }

            return off;
        }
    }

    _Use_decl_annotations_
    PerformanceTimeline BuildPerformanceTimeline(PerformanceRecording const& recording)
    {
        PerformanceTimeline timeline{};

        auto const ticksPerSecond = std::max<uint64_t>(1, recording.TicksPerSecond);
        auto const start = recording.StartTimestamp;

        // The end: Stop, or the last thing recorded when the app stopped first.
        auto stop = start;

        if (recording.StopTimestamp.has_value())
        {
            stop = std::max(start, *recording.StopTimestamp);
        }
        else
        {
            for (auto const& message : recording.Messages)
            {
                stop = std::max(stop, message.Timestamp);
            }

            for (auto const& event : recording.Events)
            {
                stop = std::max(stop, event.Timestamp);
            }
        }

        auto const clampTime = [start, stop](uint64_t timestamp) { return std::clamp(timestamp, start, stop); };

        // Everything but messages, in time order.
        std::vector<PerformanceEvent const*> events{};
        events.reserve(recording.Events.size());

        for (auto const& event : recording.Events)
        {
            if (event.Timestamp <= stop)
            {
                events.push_back(&event);
            }
        }

        std::stable_sort(events.begin(), events.end(), [](PerformanceEvent const* a, PerformanceEvent const* b) { return a->Timestamp < b->Timestamp; });

        // ---- the tempo as played ----

        std::vector<TempoSegment> segments{ TempoSegment{ start, static_cast<double>(start), 0, DefaultMicrosecondsPerQuarter } };

        // What played at the start: the last tempo at or before it, or failing that the first.
        {
            PerformanceEvent const* first{ nullptr };

            for (auto const* event : events)
            {
                if (event->Kind != PerformanceEventKind::Tempo)
                {
                    continue;
                }

                if (event->Timestamp <= start || first == nullptr)
                {
                    first = event;
                }

                if (event->Timestamp > start)
                {
                    break;
                }
            }

            if (first != nullptr)
            {
                segments.front().Microseconds = MicrosecondsPerQuarter(first->BeatsPerMinute);
            }
        }

        for (auto const* event : events)
        {
            if (event->Kind != PerformanceEventKind::Tempo || event->Timestamp <= start)
            {
                continue;
            }

            auto const microseconds = MicrosecondsPerQuarter(event->BeatsPerMinute);
            auto& last = segments.back();

            if (microseconds == last.Microseconds)
            {
                continue;
            }

            auto const elapsed = static_cast<double>(event->Timestamp) - last.FileTime;
            auto const tick = std::max(last.Tick, last.Tick + static_cast<int64_t>(std::llround(elapsed * FileTicksPerClockTick(last.Microseconds, ticksPerSecond))));

            if (tick == last.Tick)
            {
                last.Microseconds = microseconds;
                continue;
            }

            TempoSegment next{};
            next.Timestamp = event->Timestamp;
            next.Tick = tick;
            next.FileTime = last.FileTime + static_cast<double>(tick - last.Tick) / FileTicksPerClockTick(last.Microseconds, ticksPerSecond);
            next.Microseconds = microseconds;
            segments.push_back(next);
        }

        auto const tickAt = [&segments, ticksPerSecond, &clampTime](uint64_t timestamp) -> int64_t
        {
            timestamp = clampTime(timestamp);

            auto const after = std::upper_bound(segments.begin(), segments.end(), timestamp,
                [](uint64_t value, TempoSegment const& segment) { return value < segment.Timestamp; });
            auto const& segment = after == segments.begin() ? segments.front() : *std::prev(after);

            auto const elapsed = static_cast<double>(timestamp) - segment.FileTime;
            return std::max(segment.Tick, segment.Tick + static_cast<int64_t>(std::llround(elapsed * FileTicksPerClockTick(segment.Microseconds, ticksPerSecond))));
        };

        for (auto const& segment : segments)
        {
            timeline.Tempo.emplace_back(segment.Tick, segment.Microseconds);
        }

        // ---- meter, key and markers ----

        for (auto const* event : events)
        {
            auto const tick = tickAt(event->Timestamp);

            switch (event->Kind)
            {
            case PerformanceEventKind::Meter:
            {
                if (!IsValidMeter(event->Meter))
                {
                    break;
                }

                MeterChange meter = event->Meter;
                meter.Tick = tick;

                if (!timeline.Meter.empty() && timeline.Meter.back().Tick == tick)
                {
                    timeline.Meter.back() = meter;
                }
                else if (timeline.Meter.empty() || timeline.Meter.back().Numerator != meter.Numerator || timeline.Meter.back().Denominator != meter.Denominator)
                {
                    timeline.Meter.push_back(meter);
                }
                break;
            }

            case PerformanceEventKind::Key:
            {
                KeyChange key = event->Key;
                key.Tick = tick;

                if (!timeline.Keys.empty() && timeline.Keys.back().Tick == tick)
                {
                    timeline.Keys.back() = key;
                }
                else if (timeline.Keys.empty() || timeline.Keys.back().Root != key.Root || timeline.Keys.back().Scale != key.Scale)
                {
                    timeline.Keys.push_back(key);
                }
                break;
            }

            case PerformanceEventKind::Marker:
                if (!event->Text.empty())
                {
                    timeline.Markers.push_back(PerformanceTimedText{ tick, event->Text });
                }
                break;

            default:
                break;
            }
        }

        if (timeline.Meter.empty() || timeline.Meter.front().Tick != 0)
        {
            timeline.Meter.insert(timeline.Meter.begin(), MeterChange{});
        }

        // ---- the messages, in playing order ----

        std::vector<uint32_t> order{};
        order.reserve(recording.Messages.size());

        for (uint32_t i = 0; i < recording.Messages.size(); ++i)
        {
            if (recording.Messages[i].Timestamp <= stop && recording.Messages[i].Track < recording.Tracks.size())
            {
                order.push_back(i);
            }
        }

        // A note's end goes ahead of anything else at its moment, so a note played again right
        // away starts after the last one ended.
        std::stable_sort(order.begin(), order.end(), [&recording, &clampTime](uint32_t a, uint32_t b)
        {
            auto const& x = recording.Messages[a];
            auto const& y = recording.Messages[b];
            auto const xt = clampTime(x.Timestamp);
            auto const yt = clampTime(y.Timestamp);

            if (xt != yt)
            {
                return xt < yt;
            }

            return IsNoteOff(x.Words[0]) && !IsNoteOff(y.Words[0]);
        });

        std::vector<uint64_t> jumps{};

        for (auto const* event : events)
        {
            if (event->Kind == PerformanceEventKind::Marker && event->Marker == PerformanceMarkerKind::Jump && event->Timestamp > start)
            {
                jumps.push_back(event->Timestamp);
            }
        }

        // Notes started and not yet ended, oldest first for each key.
        std::map<uint64_t, std::vector<uint32_t>> held{};

        auto const endHeld = [&held, &timeline](int64_t tick)
        {
            for (auto& [key, ons] : held)
            {
                for (auto const word0 : ons)
                {
                    timeline.Messages.push_back(NoteOffFor(tick, static_cast<uint32_t>(key >> 32), word0));
                }
            }

            held.clear();
        };

        size_t nextJump{ 0 };
        timeline.Messages.reserve(order.size());

        for (auto const index : order)
        {
            auto const& message = recording.Messages[index];
            auto const timestamp = clampTime(message.Timestamp);

            // The playhead jumped: what was sounding was silenced there.
            while (nextJump < jumps.size() && jumps[nextJump] <= timestamp)
            {
                endHeld(tickAt(jumps[nextJump]));
                ++nextJump;
            }

            auto const word0 = message.Words[0];
            auto const key = NoteKey(message.Track, word0);

            if (IsNoteOn(word0))
            {
                held[key].push_back(word0);
            }
            else if (IsNoteOff(word0))
            {
                auto const found = held.find(key);

                // An end with no start here started before the recording did.
                if (found == held.end() || found->second.empty())
                {
                    continue;
                }

                found->second.erase(found->second.begin());

                if (found->second.empty())
                {
                    held.erase(found);
                }
            }

            PerformanceTimedMessage timed{};
            timed.Tick = tickAt(timestamp);
            timed.Track = message.Track;
            timed.WordCount = message.WordCount;
            timed.Words = message.Words;
            timeline.Messages.push_back(timed);
        }

        timeline.EndTick = tickAt(stop);

        // Whatever is still held ends at Stop.
        endHeld(timeline.EndTick);

        return timeline;
    }

    // ---------------------------------------------------------------- writing

    namespace
    {
        uint32_t ClampTick(_In_ int64_t tick) noexcept
        {
            return static_cast<uint32_t>(std::clamp<int64_t>(tick, 0, 0xFFFFFFF0));
        }

        // Lyric Data (Flex Data, status bank 2, status 1), put together from its packets.
        class LyricCollector
        {
        public:
            // True when the packet is Flex Data, whether or not it finished a lyric.
            bool Take(_In_ uint32_t track, _In_ std::array<uint32_t, 4> const& words, _Out_ std::string& complete)
            {
                complete.clear();

                if ((words[0] >> 28) != 0xD)
                {
                    return false;
                }

                auto const bank = (words[0] >> 8) & 0xFF;
                auto const status = words[0] & 0xFF;

                if (bank != 0x02 || status != 0x01)
                {
                    return true;
                }

                auto const form = (words[0] >> 22) & 0x03;
                auto& text = m_partial[track];

                if (form == 0 || form == 1)
                {
                    text.clear();
                }

                for (size_t i = 0; i < 12 && text.size() < MaximumPerformanceText; ++i)
                {
                    auto const value = static_cast<char>((words[1 + i / 4] >> (24 - 8 * (i % 4))) & 0xFF);

                    if (value == 0)
                    {
                        break;
                    }

                    text.push_back(value);
                }

                if (form == 0 || form == 3)
                {
                    complete = std::move(text);
                    text.clear();
                }

                return true;
            }

        private:
            std::map<uint32_t, std::string> m_partial{};
        };
    }

    _Use_decl_annotations_
    PerformanceFile WritePerformanceStandardMidiFile(PerformanceRecording const& recording)
    {
        PerformanceFile result{};
        auto const timeline = BuildPerformanceTimeline(recording);

        midifile::MidiSequence file{};
        file.Format = midifile::SequenceFormat::MultiTrack;
        file.Division.TicksPerQuarterNote = static_cast<uint16_t>(TicksPerQuarterNote);
        file.Title = ToUtf8(recording.SequenceName);

        midifile::Track conductor{};
        conductor.Name = file.Title;
        file.Tracks.push_back(conductor);

        for (auto const& [tick, microseconds] : timeline.Tempo)
        {
            midifile::TempoChange change{};
            change.Tick = ClampTick(tick);
            change.MicrosecondsPerQuarterNote = std::clamp<uint32_t>(microseconds, midifile::MinimumMicrosecondsPerQuarterNote, midifile::MaximumMicrosecondsPerQuarterNote);
            file.TempoMap.push_back(change);
        }

        for (auto const& meter : timeline.Meter)
        {
            midifile::TimeSignatureChange signature{};
            signature.Tick = ClampTick(meter.Tick);
            signature.Numerator = meter.Numerator;
            signature.DenominatorPowerOfTwo = static_cast<uint8_t>(std::countr_zero(static_cast<unsigned>(meter.Denominator)));
            file.TimeSignatureMap.push_back(signature);
        }

        for (auto const& key : timeline.Keys)
        {
            auto const signature = KeySignatureOf(key);
            file.KeySignatureMap.push_back(midifile::KeySignatureChange{ ClampTick(key.Tick), signature.Accidentals, signature.Minor });
        }

        for (auto const& marker : timeline.Markers)
        {
            file.TextEvents.push_back(midifile::TextEvent{ ClampTick(marker.Tick), 0, midifile::TextKind::Marker, ToUtf8(marker.Text) });
        }

        // A file track for each sequencer track that played something, in the order they were met.
        std::vector<uint16_t> fileTrack(recording.Tracks.size(), 0);

        // Words sent on more than one channel of a group are other languages of the same song.
        // The lowest channel with words is the one kept for each track and group.
        std::vector<std::array<uint8_t, 16>> lyricChannels(recording.Tracks.size());
        for (auto& channels : lyricChannels) { channels.fill(16); }

        for (auto const& message : timeline.Messages)
        {
            if (message.Track < fileTrack.size() && fileTrack[message.Track] == 0)
            {
                fileTrack[message.Track] = UINT16_MAX;
            }
            if (message.Track < fileTrack.size() && message.WordCount == 4)
            {
                if (auto const channel = ChannelOfLyric(message.Words[0]))
                {
                    auto& lowest = lyricChannels[message.Track][(message.Words[0] >> 24) & 0xF];
                    lowest = std::min(lowest, *channel);
                }
            }
        }

        for (size_t i = 0; i < recording.Tracks.size() && file.Tracks.size() < 0xFFFE; ++i)
        {
            if (fileTrack[i] == UINT16_MAX)
            {
                fileTrack[i] = static_cast<uint16_t>(file.Tracks.size());

                midifile::Track track{};
                track.Name = ToUtf8(recording.Tracks[i].Name);
                track.DeviceName = ToUtf8(recording.Tracks[i].DeviceName);
                file.Tracks.push_back(track);
            }
        }

        LyricCollector lyrics{};
        std::string lyric{};

        file.Events.reserve(timeline.Messages.size());
        file.EventBytes.reserve(timeline.Messages.size() * 8);

        for (auto const& message : timeline.Messages)
        {
            if (message.Track >= fileTrack.size() || fileTrack[message.Track] == 0 || fileTrack[message.Track] == UINT16_MAX)
            {
                continue;
            }

            auto const trackIndex = fileTrack[message.Track];

            // An SMF lyric meta event has no channel. Don't interleave other languages with the
            // main words. A lone recording on any one channel still keeps its words.
            if (message.WordCount == 4)
            {
                if (auto const channel = ChannelOfLyric(message.Words[0]);
                    channel && *channel != lyricChannels[message.Track][(message.Words[0] >> 24) & 0xF])
                {
                    continue;
                }
            }

            if (lyrics.Take(message.Track, message.Words, lyric))
            {
                if (!lyric.empty())
                {
                    file.TextEvents.push_back(midifile::TextEvent{ ClampTick(message.Tick), trackIndex, midifile::TextKind::Lyric, std::move(lyric) });
                }

                continue;
            }

            // The same translation the sequencer uses to play to a MIDI 1.0 device.
            auto const translated = TranslateToMidi1(message.Words.data(), message.WordCount);

            if (translated.Dropped || translated.Count == 0)
            {
                ++result.SkippedMessages;
            }

            for (uint8_t i = 0; i < translated.Count; ++i)
            {
                midifile::SequenceEvent event{};
                event.Tick = ClampTick(message.Tick);
                event.TrackIndex = trackIndex;
                event.Kind = midifile::EventKind::UniversalPacket;
                event.ByteOffset = static_cast<uint32_t>(file.EventBytes.size());
                event.ByteCount = static_cast<uint32_t>(translated.WordCounts[i]) * 4;

                auto const type = translated.Messages[i][0] >> 28;

                if (type == 0x2 || type == 0x4)
                {
                    event.Channel = static_cast<uint8_t>((translated.Messages[i][0] >> 16) & 0x0F);
                }

                auto const* bytes = reinterpret_cast<uint8_t const*>(translated.Messages[i].data());
                file.EventBytes.insert(file.EventBytes.end(), bytes, bytes + event.ByteCount);
                file.Events.push_back(event);
            }
        }

        std::stable_sort(file.TextEvents.begin(), file.TextEvents.end(),
            [](midifile::TextEvent const& a, midifile::TextEvent const& b) { return a.Tick < b.Tick; });

        file.Finalize();

        auto const written = midifile::WriteStandardMidiFile(file, result.Bytes);
        result.Succeeded = written.Succeeded();
        result.SkippedMessages += written.SkippedEventCount;

        return result;
    }

    _Use_decl_annotations_
    PerformanceFile WritePerformanceClipFile(PerformanceRecording const& recording)
    {
        PerformanceFile result{};
        auto const timeline = BuildPerformanceTimeline(recording);

        ClipFile file{};
        file.TicksPerQuarterNote = static_cast<uint16_t>(TicksPerQuarterNote);

        auto const add = [](std::vector<ClipEvent>& events, int64_t tick, uint32_t const* words, uint8_t count)
        {
            ClipEvent event{};
            event.Tick = tick;
            event.WordCount = count;
            std::copy_n(words, count, event.Words.begin());
            events.push_back(event);
        };

        uint32_t words[4]{};

        auto const bpmOf = [](uint32_t microseconds) { return 60000000.0 / static_cast<double>(std::max<uint32_t>(1, microseconds)); };

        BuildSetTempo(timeline.Tempo.empty() ? 120.0 : bpmOf(timeline.Tempo.front().second), 0, words);
        add(file.Configuration, 0, words, 4);

        BuildSetTimeSignature(timeline.Meter.front(), 0, words);
        add(file.Configuration, 0, words, 4);

        AppendMetadataText(file.Events, 0, MetadataText::ProjectName, recording.SequenceName, 0);

        for (size_t i = 1; i < timeline.Tempo.size(); ++i)
        {
            BuildSetTempo(bpmOf(timeline.Tempo[i].second), 0, words);
            add(file.Events, timeline.Tempo[i].first, words, 4);
        }

        for (size_t i = 1; i < timeline.Meter.size(); ++i)
        {
            BuildSetTimeSignature(timeline.Meter[i], 0, words);
            add(file.Events, timeline.Meter[i].Tick, words, 4);
        }

        for (auto const& marker : timeline.Markers)
        {
            AppendMetadataText(file.Events, marker.Tick, MetadataText::Unknown, marker.Text, 0);
        }

        for (auto const& message : timeline.Messages)
        {
            add(file.Events, message.Tick, message.Words.data(), message.WordCount);
        }

        // A clip file holds MIDI 2.0 Protocol messages only. What went to a MIDI 1.0 device is
        // brought up the same way the sequencer's clip export does it. This also sorts the events,
        // keeping the order of those at one tick.
        Midi2ProtocolUpgrade upgrade{};
        upgrade.Upgrade(file.Events);

        file.EndTick = timeline.EndTick;

        result.Bytes = WriteClipFile(file);
        result.Succeeded = !result.Bytes.empty();

        return result;
    }

    _Use_decl_annotations_
    PerformanceFile WritePerformanceFile(PerformanceRecording const& recording)
    {
        return recording.Format == PerformanceFileFormat::ClipFile ? WritePerformanceClipFile(recording) : WritePerformanceStandardMidiFile(recording);
    }

    _Use_decl_annotations_
    std::wstring PerformanceFileName(std::wstring const& sequenceName, std::wstring const& untitledName, PerformanceTime const& startedAt, PerformanceFileFormat format)
    {
        constexpr size_t MaximumNameLength = 120;

        auto const clean = [](std::wstring const& text)
        {
            std::wstring name{};

            for (auto const ch : text)
            {
                if (name.size() >= MaximumNameLength)
                {
                    break;
                }

                auto const bad = ch < 0x20 || ch == L'<' || ch == L'>' || ch == L':' || ch == L'"' || ch == L'/' || ch == L'\\' || ch == L'|' || ch == L'?' || ch == L'*';
                name.push_back(bad ? L'_' : ch);
            }

            // Windows drops a name's trailing dots and spaces.
            while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
            {
                name.pop_back();
            }

            while (!name.empty() && name.front() == L' ')
            {
                name.erase(name.begin());
            }

            return name;
        };

        auto name = clean(sequenceName);

        if (name.empty())
        {
            name = clean(untitledName);
        }

        return std::format(L"{} {:04}-{:02}-{:02} {:02}.{:02}.{:02}{}",
            name, startedAt.Year, startedAt.Month, startedAt.Day, startedAt.Hour, startedAt.Minute, startedAt.Second,
            format == PerformanceFileFormat::ClipFile ? L".midi2" : L".mid");
    }
}
