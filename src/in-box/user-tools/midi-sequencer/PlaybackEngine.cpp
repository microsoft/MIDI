// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PlaybackEngine.h"

#include "Intensity.h"
#include "MessageTranslation.h"
#include "MidiClipFile.h"
#include "SequenceRender.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

namespace midisequencer
{
    namespace
    {
        // Start-up and chase messages go out the moment Play is pressed, and the music starts a
        // moment later, so they're sure to arrive first.
        constexpr uint64_t StartLeadMicroseconds = 20000;

        // A note that ended is kept this long, so the mixer's meter sees even a short one.
        constexpr uint64_t MeterHoldMicroseconds = 120000;

        // A metronome click is a sixteenth note long.
        constexpr int64_t ClickTicks = TicksPerQuarterNote / 4;

        // MIDI clock: 24 pulses a quarter note. Song position counts sixteenth notes.
        constexpr int64_t TicksPerClock = TicksPerQuarterNote / 24;
        constexpr int64_t TicksPerSongPositionBeat = TicksPerQuarterNote / 4;

        constexpr uint8_t ControllerSustain = 64;
        constexpr uint8_t ControllerAllSoundOff = 120;
        constexpr uint8_t ControllerAllNotesOff = 123;

        uint32_t SystemWord(_In_ uint8_t group, _In_ uint8_t status, _In_ uint8_t data1 = 0, _In_ uint8_t data2 = 0) noexcept
        {
            return 0x10000000u | (static_cast<uint32_t>(group & 0x0F) << 24) | (static_cast<uint32_t>(status) << 16) |
                (static_cast<uint32_t>(data1 & 0x7F) << 8) | (data2 & 0x7Fu);
        }

        bool IsChannelVoice(_In_ uint32_t word0) noexcept
        {
            auto const messageType = word0 >> 28;
            return messageType == 0x2 || messageType == 0x4;
        }

        // A note still sounding where the loop goes round, or where a launch takes over, ends
        // there, and a step lock that would be put back later is put back there too, so it can't
        // land after the next pass sets it again. A lock is always set inside the window, before
        // that point, so only its restore moves.
        int64_t PlayedTick(_In_ RenderedMessage const& message, _In_ int64_t clampOffsAt) noexcept
        {
            auto const ends = message.Kind == RenderedKind::NoteOff || message.Origin == RenderedOrigin::PatternStepLock;
            return ends ? std::min(message.Tick, clampOffsAt) : message.Tick;
        }

        bool SameTimeCodeOutputs(_In_ std::vector<TimeCodeOutput> const& a, _In_ std::vector<TimeCodeOutput> const& b) noexcept
        {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](TimeCodeOutput const& x, TimeCodeOutput const& y)
            {
                return x.Endpoint == y.Endpoint && x.Group == y.Group && x.Rate == y.Rate && x.OffsetMicroseconds == y.OffsetMicroseconds &&
                    x.Start.Hours == y.Start.Hours && x.Start.Minutes == y.Start.Minutes && x.Start.Seconds == y.Start.Seconds &&
                    x.Start.Frames == y.Start.Frames;
            });
        }
    }

    _Use_decl_annotations_
    PlaybackEngine::PlaybackEngine(IEngineOutput& output, EngineClock clock) :
        m_output(output),
        m_clock(std::move(clock))
    {
        // A generator that listens to a track hears it as it plays now (design section 29). One on
        // the timeline asks in ticks that wrap with the loop; a launched one, on its own clock.
        m_hearTimeline = [this](Track const& track, int64_t fromTick, int64_t toTick, std::vector<Note>& heard)
        {
            HearLive(track, Unwrap(fromTick), Unwrap(toTick), heard);
        };

        m_hearLaunched = [this](Track const& track, int64_t fromUnwrapped, int64_t toUnwrapped, std::vector<Note>& heard)
        {
            HearLive(track, fromUnwrapped, toUnwrapped, heard);
        };
    }

    PlaybackEngine::~PlaybackEngine()
    {
        StopThread();
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetSequence(std::shared_ptr<Sequence const> sequence)
    {
        std::scoped_lock guard{ m_lock };

        if (sequence == nullptr)
        {
            return;
        }

        m_intensity = std::clamp<int32_t>(sequence->Intensity, 0, 150);

        if (m_playing && m_clock.Now)
        {
            // Keep the music where it is. A segment pins a whole tick to the moment it plays, so
            // the place is the last whole tick at or before now (or the start, in the moment
            // between Play and the music's start), at the time the map in use gives it: not now,
            // which is part way through that tick. Pinning the tick to now moved everything still
            // to come later by the part of a tick gone by, or, before the start, earlier by the
            // time left until it.
            auto const now = m_clock.Now();
            auto const anchor = std::max(now, m_segment.StartTimestamp);
            auto const tick = std::max(m_segment.StartTick, TickAtTimestamp(anchor));
            auto const tickAt = std::min(anchor, TimestampAtTick(tick));
            auto const unwrapped = Unwrap(tick);
            auto const tempoBefore = m_tempoPoints;

            // A note whose track is gone, or plays somewhere else now, ends now: nothing in the new
            // sequence would end it, and the connection it went out on may close next.
            if (m_sequence != nullptr)
            {
                for (auto& note : m_sounding)
                {
                    // The metronome's clicks belong to no track, and play out as they are.
                    if (note.HandedOver || note.TrackId.empty())
                    {
                        continue;
                    }

                    auto const before = FindTrack(*m_sequence, note.TrackId);
                    auto const after = FindTrack(*sequence, note.TrackId);

                    if (after == nullptr || after->IsFolder || (before != nullptr && !(before->Destination == after->Destination)))
                    {
                        note.OffTimestamp = note.OnTimestamp >= now ? note.OnTimestamp + 1 : now;
                        m_output.Send(note.Endpoint, note.OffTimestamp, note.OffWords, note.WordCount);
                        note.HandedOver = true;
                        TapNoteOff(note);
                    }
                }
            }

            m_sequence = std::move(sequence);
            UpdateHeardBookLocked();
            ++m_editCount;
            RebuildTempoLocked();

            // The same tempo map: the stretch of playback goes on exactly as it was.
            if (m_tempoPoints == tempoBefore)
            {
                PlanSceneThenLocked();
                return;
            }

            // A new tempo map takes over from that tick. What was already handed over stays
            // handed over.
            m_segment.StartTick = tick;
            m_segment.StartTimestamp = tickAt;
            m_segment.UnwrappedStart = unwrapped;
            RebuildTempoLocked();
            m_segment.StartSeconds = m_tempo.SecondsAtTick(tick);
            m_history.clear();

            // A tempo changed while playing, such as by tap tempo, goes into a performance being
            // recorded from here.
            if (m_tap != nullptr && !m_following)
            {
                PerformanceEvent tempo{};
                tempo.Kind = PerformanceEventKind::Tempo;
                tempo.Timestamp = tickAt;
                tempo.BeatsPerMinute = m_tempo.BeatsPerMinuteAtTick(tick);
                TapEvent(std::move(tempo));
            }

            PlanSceneThenLocked();
            return;
        }

        m_sequence = std::move(sequence);
        UpdateHeardBookLocked();
        RebuildTempoLocked();
        PlanSceneThenLocked();
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetSettings(EngineSettings const& settings)
    {
        std::scoped_lock guard{ m_lock };

        // Time code that changes while playing is told where it is again at the next sweep.
        if (!SameTimeCodeOutputs(m_settings.TimeCodeOutputs, settings.TimeCodeOutputs))
        {
            m_timeCodeNext.clear();
        }

        m_settings = settings;
        m_settings.LookAheadMicroseconds = std::clamp<uint32_t>(m_settings.LookAheadMicroseconds, 2000, 1000000);
        m_settings.SweepMicroseconds = std::clamp<uint32_t>(m_settings.SweepMicroseconds, 1000, 50000);

        // A loop shorter than a sixteenth note would go round faster than the engine sweeps.
        if (m_settings.LoopEnd - m_settings.LoopStart < TicksPerQuarterNote / 4 || m_settings.LoopStart < 0)
        {
            m_settings.LoopEnabled = false;
        }

        // Turning the loop on while playing past its end leaves playback where it is.
        if (m_playing && m_settings.LoopEnabled && m_clock.Now)
        {
            if (TickAtTimestamp(m_clock.Now()) >= m_settings.LoopEnd)
            {
                m_settings.LoopEnabled = false;
            }
        }

        // A scene's Then counts bars around the loop.
        PlanSceneThenLocked();
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetDestinationLookup(std::function<DestinationInfo(EndpointRef const&, uint8_t)> lookup)
    {
        std::scoped_lock guard{ m_lock };
        m_lookup = std::move(lookup);
    }

    _Use_decl_annotations_
    uint64_t PlaybackEngine::TimestampAtTick(int64_t tick) const noexcept
    {
        // Following, the music moves on from the last pulse at the pulses' pace.
        auto const seconds = m_following && m_followTicksPerSecond > 0
            ? static_cast<double>(tick - m_segment.StartTick) / m_followTicksPerSecond
            : m_tempo.SecondsAtTick(tick) - m_segment.StartSeconds;
        auto const offset = std::llround(seconds * static_cast<double>(m_clock.TicksPerSecond));

        if (offset < 0)
        {
            auto const back = static_cast<uint64_t>(-offset);
            return back >= m_segment.StartTimestamp ? 1 : m_segment.StartTimestamp - back;
        }

        return m_segment.StartTimestamp + static_cast<uint64_t>(offset);
    }

    _Use_decl_annotations_
    uint64_t PlaybackEngine::EarlierBy(uint64_t timestamp, int64_t microseconds) const noexcept
    {
        auto const ticks = microseconds * static_cast<int64_t>(m_clock.TicksPerSecond) / 1000000;
        return static_cast<uint64_t>(std::max<int64_t>(1, static_cast<int64_t>(timestamp) - ticks));
    }

    // How much earlier than the beat a clock output's pulses go: its device's offset, less the
    // output's own. Negative means later.
    _Use_decl_annotations_
    int64_t PlaybackEngine::ClockLeadMicroseconds(ClockOutput const& output) const
    {
        return static_cast<int64_t>(LookupDestination(output.Endpoint, output.Group).OffsetMicroseconds) - output.OffsetMicroseconds;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::TimeCodeLeadMicroseconds(TimeCodeOutput const& output) const
    {
        return static_cast<int64_t>(LookupDestination(output.Endpoint, output.Group).OffsetMicroseconds) - output.OffsetMicroseconds;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::TrackLeadMicroseconds(Track const& track, DestinationInfo const& info) noexcept
    {
        auto const offset = std::clamp<int64_t>(track.PlaybackOffsetMs, -MaximumPlaybackOffsetMs, MaximumPlaybackOffsetMs);
        return static_cast<int64_t>(info.OffsetMicroseconds) - offset * 1000;
    }

    // The furthest ahead of the beat anything is sent.
    uint64_t PlaybackEngine::LongestLeadMicroseconds() const
    {
        int64_t longest{ 0 };

        if (m_sequence != nullptr)
        {
            ForEachTrack(*m_sequence, [this, &longest](Track const& track, size_t)
            {
                if (!track.IsFolder)
                {
                    longest = std::max<int64_t>(longest, TrackLeadMicroseconds(track, LookupDestination(track.Destination)));
                }

                return true;
            });
        }

        if (m_settings.Metronome.Enabled && !m_settings.Metronome.Endpoint.IsEmpty())
        {
            longest = std::max<int64_t>(longest, LookupDestination(m_settings.Metronome.Endpoint, m_settings.Metronome.Group).OffsetMicroseconds);
        }

        for (auto const& output : m_settings.ClockOutputs)
        {
            longest = std::max(longest, ClockLeadMicroseconds(output));
        }

        for (auto const& output : m_settings.TimeCodeOutputs)
        {
            longest = std::max(longest, TimeCodeLeadMicroseconds(output));
        }

        return static_cast<uint64_t>(longest);
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::TickAtTimestamp(uint64_t timestamp) const noexcept
    {
        auto const elapsed = timestamp >= m_segment.StartTimestamp
            ? static_cast<double>(timestamp - m_segment.StartTimestamp)
            : -static_cast<double>(m_segment.StartTimestamp - timestamp);

        if (m_following && m_followTicksPerSecond > 0)
        {
            return m_segment.StartTick + static_cast<int64_t>(std::floor(elapsed / static_cast<double>(m_clock.TicksPerSecond) * m_followTicksPerSecond + 1e-9));
        }

        return m_tempo.TickAtSeconds(m_segment.StartSeconds + elapsed / static_cast<double>(m_clock.TicksPerSecond));
    }

    _Use_decl_annotations_
    double PlaybackEngine::SecondsAtTimestamp(uint64_t timestamp) const noexcept
    {
        auto const elapsed = static_cast<double>(timestamp) - static_cast<double>(m_segment.StartTimestamp);
        return m_segment.StartSeconds + elapsed / static_cast<double>(m_clock.TicksPerSecond);
    }

    int64_t PlaybackEngine::SegmentEnd() const noexcept
    {
        return m_settings.LoopEnabled && !m_following && m_segment.StartTick < m_settings.LoopEnd ? m_settings.LoopEnd : INT64_MAX;
    }

    _Use_decl_annotations_
    DestinationInfo PlaybackEngine::LookupDestination(EndpointRef const& endpoint, uint8_t group) const
    {
        return m_lookup ? m_lookup(endpoint, group) : DestinationInfo{};
    }

    _Use_decl_annotations_
    DestinationInfo PlaybackEngine::LookupDestination(TrackDestination const& destination) const
    {
        auto info = LookupDestination(destination.Endpoint, destination.Group);

        switch (destination.Protocol)
        {
        case ProtocolChoice::Midi1: info.SpeaksMidi2 = false; break;
        case ProtocolChoice::Midi2: info.SpeaksMidi2 = true; break;
        default: break;
        }

        return info;
    }

    _Use_decl_annotations_
    void PlaybackEngine::RememberChannel(EndpointRef const& endpoint, bool midi2, uint32_t word0)
    {
        if (!IsChannelVoice(word0))
        {
            return;
        }

        auto const group = static_cast<uint8_t>((word0 >> 24) & 0x0F);
        auto const channel = static_cast<uint8_t>((word0 >> 16) & 0x0F);

        auto const known = std::any_of(m_channelsUsed.begin(), m_channelsUsed.end(), [&](ChannelKey const& key)
        {
            return key.Group == group && key.Channel == channel && key.Endpoint == endpoint;
        });

        if (!known)
        {
            m_channelsUsed.push_back(ChannelKey{ endpoint, group, channel, midi2 });
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendTo(EndpointRef const& endpoint, bool midi2, uint64_t timestamp, uint32_t const* words, uint8_t wordCount)
    {
        if (endpoint.IsEmpty() || wordCount == 0)
        {
            return;
        }

        auto const translated = midi2 ? TranslateToMidi2(words, wordCount) : TranslateToMidi1(words, wordCount);

        if (translated.Dropped)
        {
            ++m_counters.MessagesDropped;
        }

        for (uint8_t i = 0; i < translated.Count; ++i)
        {
            m_output.Send(endpoint, timestamp, translated.Messages[i].data(), translated.WordCounts[i]);
            RememberChannel(endpoint, midi2, translated.Messages[i][0]);
            ++m_counters.MessagesSent;
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendStartup(Track const& track, uint64_t timestamp, uint64_t beat, bool send)
    {
        auto const info = LookupDestination(track.Destination);

        for (auto message : track.Startup)
        {
            ApplyDestination(track.Destination, message.Words, message.WordCount);

            if (send)
            {
                SendTo(track.Destination.Endpoint, info.SpeaksMidi2, timestamp, message.Words.data(), message.WordCount);
            }

            TapMessage(track, beat, message.Words.data(), message.WordCount);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendChase(Track const& track, int64_t fromTick, uint64_t timestamp, uint64_t beat, size_t* passesLeft, bool send)
    {
        if (fromTick <= 0)
        {
            return;
        }

        // Lanes aren't chased: the first render after a start sends where each one is.
        RenderOptions options{};
        options.Lanes = false;
        options.PassesLeft = passesLeft;

        std::vector<RenderedMessage> earlier{};
        RenderTrack(*m_sequence, track, 0, fromTick, earlier, options);

        // The last value of each thing a channel remembers. Controllers sort first, by number, so
        // bank select goes before program change; pitch bend and pressure go last.
        std::map<uint64_t, RenderedMessage> last{};

        for (auto& message : earlier)
        {
            // A pattern's event steps are only for what's still to play: a jump into the middle of a
            // pattern doesn't send the ones that came before.
            if (message.Kind != RenderedKind::Other || message.Origin == RenderedOrigin::PatternEventStep || !IsChannelVoice(message.Words[0]))
            {
                continue;
            }

            ApplyDestination(track.Destination, message.Words, message.WordCount);

            auto const word0 = message.Words[0];
            auto const status = (word0 >> 20) & 0x0F;
            auto const channelKey = static_cast<uint64_t>((word0 >> 16) & 0xFF) << 32;

            uint64_t order{ 0 };

            switch (status)
            {
            case 0xB: order = 0x100 + ((word0 >> 8) & 0x7F); break;     // controllers, by number
            case 0xC: order = 0x200; break;                             // program
            case 0xE: order = 0x300; break;                             // pitch bend
            case 0xD: order = 0x301; break;                             // channel pressure
            default: continue;                                          // notes, per-note and the rest aren't state
            }

            last[channelKey | order] = message;
        }

        auto const info = LookupDestination(track.Destination);

        for (auto const& [key, message] : last)
        {
            if (send)
            {
                SendTo(track.Destination.Endpoint, info.SpeaksMidi2, timestamp, message.Words.data(), message.WordCount);
            }

            TapMessage(track, beat, message.Words.data(), message.WordCount);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::Play(int64_t fromTick)
    {
        {
            std::scoped_lock guard{ m_lock };

            // While following, the other device starts playback.
            if (m_following || !StartLocked(fromTick, 0, false))
            {
                return;
            }
        }

        Sweep();
    }

    // Starts the music at a tick, at a time, or as soon as it safely can when the time is 0. A
    // jump moves music that's already playing: followers get a song position, not start or continue.
    _Use_decl_annotations_
    bool PlaybackEngine::StartLocked(int64_t fromTick, uint64_t startTimestamp, bool jumping)
    {
        if (m_sequence == nullptr || !m_clock.Now)
        {
            return false;
        }

        if (m_playing)
        {
            SendSilence(0);
        }

        auto const now = m_clock.Now();

        // Live transpose: a jump keeps the amount playing now, and a start the one set while stopped.
        ResetTransposeLocked(m_playing && now >= m_segment.StartTimestamp ? TransposeAt(Unwrap(TickAtTimestamp(now))) : TransposeAt(m_segment.UnwrappedStart));

        // A chord from the keyboard is kept the same way, and starts again where this does.
        auto const liveChord = (m_playing && now >= m_segment.StartTimestamp ? LiveChordAt(Unwrap(TickAtTimestamp(now))) : LiveChordAt(m_segment.UnwrappedStart)).Chord;

        // A live tempo (design section 77) carries on from a jump, ramp and all. At a start there's
        // none: Stop put the song's back.
        auto const liveTempoFrom = m_playing && now >= m_segment.StartTimestamp ? Unwrap(TickAtTimestamp(now)) : m_segment.UnwrappedStart;
        auto const jumpingLiveTempo = m_playing;

        m_segment.StartTick = std::max<int64_t>(0, fromTick);

        // Late enough that the device needing its messages earliest still gets them in time.
        m_segment.StartTimestamp = startTimestamp != 0
            ? std::max(startTimestamp, now + 1)
            : now + (StartLeadMicroseconds + LongestLeadMicroseconds()) * m_clock.TicksPerSecond / 1000000;
        m_segment.UnwrappedStart = m_segment.StartTick;

        if (jumpingLiveTempo)
        {
            ShiftLiveTempo(m_liveTempo, liveTempoFrom, m_segment.UnwrappedStart);
        }

        RebuildTempoLocked();
        m_segment.StartSeconds = m_tempo.SecondsAtTick(m_segment.StartTick);
        m_history.clear();
        ResetLiveChordLocked(liveChord);

        // Performance effects start again with the music: Fill held carries on, and a time
        // effect waits to be pressed again.
        ResetEffectsLocked();

        // A start inside the loop's end plays on; the loop applies only from inside it.
        m_renderedUntil.clear();

        // The previews forget what was heard before: unwrapped ticks start again from here.
        m_heardRun.fetch_add(1, std::memory_order_release);

        m_metronomeUntil = m_segment.StartTick;
        m_clockUntil = m_segment.StartTick;
        m_tempoSent = std::numeric_limits<double>::quiet_NaN();
        m_sounding.clear();
        m_channelsUsed.clear();
        m_arpeggiated.clear();

        // A launched clip starts again from its beginning; anything waiting goes.
        for (auto& [id, state] : m_launch)
        {
            state.Pending = false;

            if (state.Mode == TrackPlayMode::Clip)
            {
                state.ClipStartUnwrapped = m_segment.UnwrappedStart;
            }
        }

        // So does the count for the last scene's Then.
        RestartSceneThenLocked();

        auto const startTick = m_segment.StartTick;

        // A performance being recorded starts here, or notes a jump here.
        auto const wasPlaying = m_playing;

        if (m_tap != nullptr)
        {
            PerformanceEvent event{};
            event.Kind = wasPlaying ? PerformanceEventKind::Marker : PerformanceEventKind::Start;
            event.Marker = PerformanceMarkerKind::Jump;
            event.Timestamp = m_segment.StartTimestamp;
            TapEvent(std::move(event));
            TapStateAt(startTick, m_segment.StartTimestamp);

            if (!wasPlaying && m_transposeBase != 0 && m_sequence->LiveTranspose)
            {
                auto transpose = TransposeMarker(m_transposeBase, startTick);
                transpose.Timestamp = m_segment.StartTimestamp;
                TapEvent(std::move(transpose));
            }

            if (!wasPlaying && m_liveChordBase.Chord.has_value())
            {
                auto chord = LiveChordMarker(m_liveChordBase.Chord, startTick);
                chord.Timestamp = m_segment.StartTimestamp;
                TapEvent(std::move(chord));
            }

            if (!wasPlaying && m_fillBase)
            {
                auto fill = EffectMarker(PerformanceEffect::Fill);
                fill.Timestamp = m_segment.StartTimestamp;
                TapEvent(std::move(fill));
            }
        }

        // Markers waiting from before a jump are gone with what they marked. One left from while
        // stopped, such as a scene launched to start playback, goes at the start.
        if (wasPlaying)
        {
            m_tapWaiting.clear();
        }
        else
        {
            for (auto& [at, marker] : m_tapWaiting)
            {
                at = m_segment.UnwrappedStart;
            }
        }

        m_tapUntil = startTick;

        // One budget of passes for catching every track up, however many there are.
        auto passesLeft = MaximumRenderedPasses;
        auto const beat = m_segment.StartTimestamp;

        ForEachTrack(*m_sequence, [this, startTick, beat, &passesLeft](Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                SendStartup(track, 0, beat);

                auto const state = m_launch.find(track.Id);

                if (state == m_launch.end() || state->second.Mode == TrackPlayMode::Timeline)
                {
                    SendChase(track, startTick, 0, beat, &passesLeft);
                }
            }

            return true;
        });

        for (auto const& output : m_settings.ClockOutputs)
        {
            auto const position = std::min<int64_t>(startTick / TicksPerSongPositionBeat, 0x3FFF);
            auto const pointer = SystemWord(output.Group, 0xF2, static_cast<uint8_t>(position & 0x7F), static_cast<uint8_t>(position >> 7));

            if (jumping)
            {
                if (output.SendSongPosition)
                {
                    m_output.Send(output.Endpoint, EarlierBy(m_segment.StartTimestamp, ClockLeadMicroseconds(output)) - 1, &pointer, 1);
                }

                continue;
            }

            if (startTick == 0)
            {
                if (output.SendStartStop)
                {
                    auto const start = SystemWord(output.Group, 0xFA);
                    m_output.Send(output.Endpoint, EarlierBy(m_segment.StartTimestamp, ClockLeadMicroseconds(output)), &start, 1);
                }
            }
            else
            {
                if (output.SendSongPosition)
                {
                    m_output.Send(output.Endpoint, 0, &pointer, 1);
                }

                if (output.SendStartStop)
                {
                    auto const resume = SystemWord(output.Group, 0xFB);
                    m_output.Send(output.Endpoint, EarlierBy(m_segment.StartTimestamp, ClockLeadMicroseconds(output)), &resume, 1);
                }
            }
        }

        LocateTimeCode(m_segment.StartTimestamp);

        m_playing = true;
        return true;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendSilence(uint64_t timestamp)
    {
        auto const now = m_clock.Now ? m_clock.Now() : 0;

        // First, end every note that's still sounding or still to start. One whose start is still
        // waiting in the service ends just after it, so the end can't arrive first and leave it on.
        for (auto const& note : m_sounding)
        {
            if (note.OffTimestamp > now)
            {
                auto const at = note.OnTimestamp > now ? std::max(timestamp, note.OnTimestamp + 1) : timestamp;
                m_output.Send(note.Endpoint, at, note.OffWords, note.WordCount);
            }
        }

        // Then sustain off before all notes off, so a held pedal doesn't keep them ringing, then
        // all sound off and pitch bend back to the center. Only on channels this sequence used:
        // other apps may be playing the same device.
        for (auto const& key : m_channelsUsed)
        {
            auto const send = [&](uint8_t controller)
            {
                uint32_t words[2]{};

                if (key.Midi2)
                {
                    words[0] = 0x40B00000u | (static_cast<uint32_t>(key.Group) << 24) | (static_cast<uint32_t>(key.Channel) << 16) | (static_cast<uint32_t>(controller) << 8);
                    m_output.Send(key.Endpoint, timestamp, words, 2);
                }
                else
                {
                    words[0] = 0x20B00000u | (static_cast<uint32_t>(key.Group) << 24) | (static_cast<uint32_t>(key.Channel) << 16) | (static_cast<uint32_t>(controller) << 8);
                    m_output.Send(key.Endpoint, timestamp, words, 1);
                }
            };

            send(ControllerSustain);
            send(ControllerAllNotesOff);
            send(ControllerAllSoundOff);

            uint32_t bend[2]{};

            if (key.Midi2)
            {
                bend[0] = 0x40E00000u | (static_cast<uint32_t>(key.Group) << 24) | (static_cast<uint32_t>(key.Channel) << 16);
                bend[1] = 0x80000000u;
                m_output.Send(key.Endpoint, timestamp, bend, 2);
            }
            else
            {
                bend[0] = 0x20E00040u | (static_cast<uint32_t>(key.Group) << 24) | (static_cast<uint32_t>(key.Channel) << 16);
                m_output.Send(key.Endpoint, timestamp, bend, 1);
            }
        }
    }

    void PlaybackEngine::Stop()
    {
        std::scoped_lock guard{ m_lock };
        StopLocked();
    }

    void PlaybackEngine::StopLocked()
    {
        m_followFreeRunning = false;
        m_followKeepingOn = false;

        if (!m_playing || !m_clock.Now)
        {
            return;
        }

        m_playing = false;

        // The previews go back to what they show while stopped.
        m_heardRun.fetch_add(1, std::memory_order_release);

        auto const now = m_clock.Now();
        auto const again = now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + 10000) * m_clock.TicksPerSecond / 1000000;

        // A performance being recorded ends here: what's still held ends with it.
        if (m_tap != nullptr)
        {
            PerformanceEvent stop{};
            stop.Kind = PerformanceEventKind::Stop;
            stop.Timestamp = now;
            TapEvent(std::move(stop));
        }

        m_tapWaiting.clear();

        // Now, for what's sounding, and again once everything already handed over has played.
        SendSilence(0);
        SendSilence(again);

        // Pulses already handed over still go out, so stop follows the last of them.
        auto const lastPulse = ((m_clockUntil - 1) / TicksPerClock) * TicksPerClock;

        for (auto const& output : m_settings.ClockOutputs)
        {
            if (output.SendStartStop)
            {
                uint64_t at{ 0 };

                if (output.SendClock && m_clockUntil > m_segment.StartTick && lastPulse >= m_segment.StartTick)
                {
                    auto const after = EarlierBy(TimestampAtTick(lastPulse), ClockLeadMicroseconds(output)) + 1;
                    at = after > now ? after : 0;
                }

                auto const stop = SystemWord(output.Group, 0xFC);
                m_output.Send(output.Endpoint, at, &stop, 1);
            }
        }

        // Time code receivers are told where it stopped, once what was handed over has played.
        auto const stoppedAt = std::max(m_segment.StartSeconds, SecondsAtTimestamp(now));

        for (auto const& output : m_settings.TimeCodeOutputs)
        {
            SendFullFrame(output, again, stoppedAt);
        }

        m_timeCodeNext.clear();

        // Following, it stopped where the other device's clock got to.
        m_segment.StartTick = m_following ? static_cast<int64_t>(m_followNextPulse) * TicksPerClock : std::max<int64_t>(0, TickAtTimestamp(now));
        m_segment.UnwrappedStart = m_segment.StartTick;
        m_history.clear();
        m_sounding.clear();

        // A live tempo ends with the music: the song's own tempo again, with Half tempo or Double
        // tempo as last asked for (design section 77).
        ClearLiveTempo(m_liveTempo);
        RebuildTempoLocked();
        m_segment.StartSeconds = m_tempo.SecondsAtTick(m_segment.StartTick);

        // Live transpose goes back to as written (Pete, December 7 2026). A key pressed while
        // stopped sets where the next Play starts.
        ResetTransposeLocked(0);

        // So do chords from the keyboard: back to the row.
        ResetLiveChordLocked(std::nullopt);

        // And performance effects end. Only Fill still held is kept, for the next Play.
        ResetEffectsLocked();

        // Keys still down stay down, but nothing latched plays on, and the next keys start their
        // order from the beginning.
        for (auto& [id, keys] : m_keys)
        {
            keys.Restart();
        }

        m_arpeggiating.clear();

        for (auto& [id, state] : m_launch)
        {
            state.Pending = false;
        }

        // A scene's Then waits for the next Play, and starts counting again there.
        m_sceneFollow.Started = false;
        m_sceneFollow.Counting = false;
    }

    _Use_decl_annotations_
    void PlaybackEngine::Locate(int64_t tick)
    {
        std::scoped_lock guard{ m_lock };

        // Following, the other device says where playback is.
        if (m_playing || m_following)
        {
            return;
        }

        m_segment.StartTick = std::max<int64_t>(0, tick);
        m_segment.UnwrappedStart = m_segment.StartTick;
        RebuildTempoLocked();
        m_segment.StartSeconds = m_tempo.SecondsAtTick(m_segment.StartTick);
        m_history.clear();
    }

    bool PlaybackEngine::IsPlaying() const
    {
        std::scoped_lock guard{ m_lock };
        return m_playing;
    }

    int64_t PlaybackEngine::PositionTick() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return m_segment.StartTick;
        }

        auto const tick = TickAtTimeLocked(m_clock.Now());
        return tick < 0 ? m_segment.StartTick : tick;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::TickAtTime(uint64_t timestamp) const
    {
        std::scoped_lock guard{ m_lock };
        return TickAtTimeLocked(timestamp);
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::TickAtTimeLocked(uint64_t timestamp) const
    {
        if (!m_playing)
        {
            return -1;
        }

        if (m_following)
        {
            return std::max<int64_t>(0, TickAtTimestamp(timestamp));
        }

        auto const at = [this, timestamp](Segment const& segment)
        {
            auto const elapsed = timestamp >= segment.StartTimestamp
                ? static_cast<double>(timestamp - segment.StartTimestamp)
                : -static_cast<double>(segment.StartTimestamp - timestamp);

            auto const& tempo = segment.Tempo != nullptr ? *segment.Tempo : m_tempo;
            auto const tick = tempo.TickAtSeconds(segment.StartSeconds + elapsed / static_cast<double>(m_clock.TicksPerSecond));
            return std::max(segment.StartTick, tick);
        };

        if (timestamp >= m_segment.StartTimestamp || m_history.empty())
        {
            return at(m_segment);
        }

        // Before the loop went round: the segment it was played in.
        for (auto it = m_history.rbegin(); it != m_history.rend(); ++it)
        {
            if (timestamp >= it->StartTimestamp)
            {
                return at(*it);
            }
        }

        return at(m_history.front());
    }

    _Use_decl_annotations_
    bool PlaybackEngine::IsAudible(Track const& track, bool anySolo, bool insideSoloedFolder, bool insideMutedFolder) const noexcept
    {
        if (track.Muted || insideMutedFolder)
        {
            return false;
        }

        return !anySolo || track.Soloed || insideSoloedFolder;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepTracks(std::vector<Track> const& tracks, uint64_t now, bool anySolo, bool insideSoloedFolder, bool insideMutedFolder)
    {
        for (auto const& track : tracks)
        {
            if (track.IsFolder)
            {
                SweepTracks(track.Children, now, anySolo, insideSoloedFolder || track.Soloed, insideMutedFolder || track.Muted);
                continue;
            }

            SweepTrack(track, now, IsAudible(track, anySolo, insideSoloedFolder, insideMutedFolder));
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepTrack(Track const& track, uint64_t now, bool audible)
    {
        auto const info = LookupDestination(track.Destination);
        auto const lead = TrackLeadMicroseconds(track, info);

        // A destination that needs its messages early is handed them that much sooner. One that
        // plays late is handed them as usual, with later times on them.
        auto const horizon = PlanUntil(now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + static_cast<uint64_t>(std::max<int64_t>(0, lead))) * m_clock.TicksPerSecond / 1000000);
        auto const horizonTick = std::min(TickAtTimestamp(horizon), SegmentEnd());

        auto found = m_renderedUntil.find(track.Id);
        auto const from = found == m_renderedUntil.end() ? m_segment.StartTick : found->second;

        if (horizonTick <= from)
        {
            return;
        }

        auto& state = m_launch[track.Id];
        auto* const heard = HeardRingLocked(track.Id);

        RenderOptions options{};
        options.Midi2 = info.SpeaksMidi2;
        options.LaneStepTicks = LaneStepTicks(m_fastestTempo, info.AutomationIntervalMilliseconds);
        options.Lyrics = true;

        // An arpeggiator that plays what's held on the source steps through these keys.
        auto& keys = m_keys[track.Id];
        keys.Used = false;
        options.Arpeggiator = &keys;
        options.Frozen = &m_frozen;

        // Lanes send where they are after a start, the loop going round, an edit made while
        // playing, or a mute ending. Otherwise they send only where they change.
        auto& editsSeen = m_editsSeen[track.Id];
        auto startValues = found == m_renderedUntil.end() || editsSeen != m_editCount || (audible && m_inaudible.contains(track.Id));
        editsSeen = m_editCount;

        if (audible)
        {
            m_inaudible.erase(track.Id);
        }
        else
        {
            m_inaudible.insert(track.Id);
        }

        std::vector<RenderedMessage> messages{};
        auto cursor = Unwrap(from);
        auto const end = Unwrap(horizonTick);

        // A launch or a stop that falls inside this stretch splits it: what played before, up to
        // that point, and what plays after, from it. So does a performance effect starting or
        // ending on a track with Effects on (PlaybackEngineEffects.cpp). A muted track still moves
        // on, so unmuting it doesn't play what was skipped.
        auto const effects = EffectsTrack(track);

        for (int guard = 0; cursor < end && guard < 16; ++guard)
        {
            if (StartEffectRunIfDue(track, cursor, lead))
            {
                startValues = true;
            }

            auto stretchEnd = end;
            auto switching = state.Pending && state.PendingAtUnwrapped < end;

            if (switching)
            {
                stretchEnd = std::max(cursor, state.PendingAtUnwrapped);
            }

            // An effect that changes first ends the stretch there, and the launch waits for the next.
            auto const effectCut = effects ? NextTimeEffectChange(cursor, stretchEnd) : stretchEnd;
            auto const cutting = effectCut < stretchEnd;

            if (cutting)
            {
                stretchEnd = effectCut;
                switching = false;
            }

            if (stretchEnd > cursor)
            {
                // A live transpose change inside the stretch splits it too, so each piece is
                // rendered, and its generators read the Key and chords row, at one amount. So does
                // a chord from the keyboard, on every track, and Fill on tracks with Effects on.
                auto const transposes = TransposesTrack(track);

                for (auto piece = cursor; piece < stretchEnd;)
                {
                    auto const pieceEnd = NextFillChange(piece, NextLiveChordChange(piece, transposes ? NextTransposeChange(piece, stretchEnd) : stretchEnd));
                    auto const amount = transposes ? TransposeAt(piece) : 0;

                    messages.clear();
                    options.LaneStartValues = startValues;
                    options.HearEpoch = HearingEpoch();
                    options.HarmonyShift = amount;
                    options.HarmonyShiftInScaleSteps = m_transposeSettings.Mode == TransposeMode::ScaleSteps;
                    options.NoTransposeKey = m_transposeSettings.NoTransposeKey;
                    options.Fill = effects && FillAt(piece);
                    SetLiveChordOptions(piece, options);

                    // What frozen generators play in this piece goes in the heard record with it.
                    m_heardPins = HeardPins{};
                    m_frozen.CapturePins(&m_heardPins);
                    RenderEffect(track, state, piece, pieceEnd, options, messages);
                    m_frozen.CapturePins(nullptr);
                    WriteHeardLocked(heard, state, piece, pieceEnd, transposes, options);

                    startValues = false;
                    piece = pieceEnd;

                    if (!audible)
                    {
                        continue;
                    }

                    // What a repeat takes its slice from: what was heard, before it's moved.
                    if (effects || m_effectPlayed.contains(track.Id))
                    {
                        KeepEffectPlayed(track, messages, pieceEnd);
                    }

                    // Moved once, here, so what's recorded is what's heard.
                    MoveForLiveTranspose(track.Id, transposes, amount, messages);

                    auto const clampOffsAt = switching || cutting ? Wrap(stretchEnd) : SegmentEnd();

                    // What an arpeggiator played, for recording, before the destination changes it.
                    // The window takes these every frame; a window that doesn't loses the oldest.
                    constexpr size_t MaximumArpeggiated = 16384;

                    for (auto const& message : messages)
                    {
                        if (message.Arpeggiated && m_arpeggiated.size() < MaximumArpeggiated)
                        {
                            auto const at = PlayedTick(message, clampOffsAt);
                            m_arpeggiated.push_back(ArpeggiatedNote{ track.Id, TimestampAtTick(at), message.Words, message.WordCount });
                        }
                        else if (!message.Arpeggiated && state.Mode == TrackPlayMode::Clip && m_recorded.contains(track.Id) &&
                            m_played.size() < MaximumArpeggiated && message.WordCount > 0)
                        {
                            // What a launched clip plays on a track being recorded: its channel
                            // voice messages, not its lyrics.
                            auto const type = message.Words[0] >> 28;

                            if (type == 0x2 || type == 0x4)
                            {
                                auto const at = PlayedTick(message, clampOffsAt);
                                m_played.push_back(ArpeggiatedNote{ track.Id, TimestampAtTick(at), message.Words, message.WordCount });
                            }
                        }
                    }

                    SendRendered(track, info, clampOffsAt, now, messages);
                }
            }

            if (switching)
            {
                // Notes this track started in an earlier sweep end where the launch takes over too,
                // ahead of anything the new mode starts there.
                auto const switchAt = EarlierBy(TimestampAtTick(Wrap(stretchEnd)), lead);

                for (auto& note : m_sounding)
                {
                    if (note.TrackId == track.Id && !note.HandedOver && note.OffTimestamp > switchAt)
                    {
                        note.OffTimestamp = std::max(switchAt, note.OnTimestamp + 1);
                        m_output.Send(note.Endpoint, note.OffTimestamp, note.OffWords, note.WordCount);
                        ++m_counters.MessagesSent;
                        note.HandedOver = true;
                        TapNoteOff(note);
                    }
                }

                // What a launched clip played on a track being recorded is cut off here in the
                // take too: a marker with no words, at the switch itself.
                if (state.Mode == TrackPlayMode::Clip && m_recorded.contains(track.Id) && m_played.size() < 16384)
                {
                    m_played.push_back(ArpeggiatedNote{ track.Id, TimestampAtTick(Wrap(stretchEnd)), {}, 0 });
                }

                state.Mode = state.PendingMode;
                state.ClipId = state.PendingClipId;
                state.Slot = state.PendingSlot;
                state.ClipStartUnwrapped = state.PendingAtUnwrapped;
                state.Pending = false;
                startValues = true;
                ReanchorEffect(track.Id, stretchEnd);

                // Back on the timeline part way through: each channel gets what it would have by now.
                if (state.Mode == TrackPlayMode::Timeline && audible)
                {
                    SendChase(track, Wrap(stretchEnd), EarlierBy(TimestampAtTick(Wrap(stretchEnd)), lead), TimestampAtTick(Wrap(stretchEnd)));
                }
            }

            cursor = stretchEnd;
        }

        if (keys.Used)
        {
            m_arpeggiating.insert(track.Id);
        }
        else
        {
            m_arpeggiating.erase(track.Id);
        }

        m_renderedUntil[track.Id] = horizonTick;
    }

    _Use_decl_annotations_
    void PlaybackEngine::RenderMode(Track const& track, TrackLaunch const& state, int64_t fromUnwrapped, int64_t toUnwrapped, RenderOptions const& options, std::vector<RenderedMessage>& messages)
    {
        switch (state.Mode)
        {
        case TrackPlayMode::Timeline:
        {
            // Its listeners hear in the timeline's ticks.
            auto timelineOptions = options;
            timelineOptions.HearTrack = &m_hearTimeline;
            RenderTrack(*m_sequence, track, Wrap(fromUnwrapped), Wrap(toUnwrapped), messages, timelineOptions);
            break;
        }

        case TrackPlayMode::Clip:
        {
            auto const clip = FindClip(*m_sequence, state.ClipId);

            if (clip == nullptr)
            {
                break;
            }

            // A launched clip loops from where it was launched, on its own clock, whatever the
            // timeline's loop does. The lyrics follow the timeline, so they stay out of it.
            Track launched{};
            launched.Id = track.Id;
            launched.Destination = track.Destination;
            launched.Timeline.push_back(Placement{ state.ClipId, state.ClipStartUnwrapped, clip->Loop ? INT64_MAX / 4 : clip->Length });

            auto launchedOptions = options;
            launchedOptions.Lyrics = false;

            // Its listeners hear on its own clock.
            launchedOptions.HearTrack = &m_hearLaunched;

            // The Key and chords row is on the timeline's clock, so a launched clip that follows
            // it looks there with its ticks wrapped as they'll be sent.
            std::function<int64_t(int64_t)> const songTick = [this](int64_t tick) { return Wrap(tick); };
            launchedOptions.SongTick = &songTick;

            RenderTrack(*m_sequence, launched, fromUnwrapped, toUnwrapped, messages, launchedOptions);

            for (auto& message : messages)
            {
                message.Tick = Wrap(message.Tick);
            }

            break;
        }

        case TrackPlayMode::Stopped:
        default:
            break;
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::HearLive(Track const& track, int64_t fromUnwrapped, int64_t toUnwrapped, std::vector<Note>& heard)
    {
        if (m_sequence == nullptr)
        {
            return;
        }

        auto const state = m_launch.find(track.Id);
        auto const mode = state == m_launch.end() ? TrackPlayMode::Timeline : state->second.Mode;

        ListenContext context{};
        context.Document = m_sequence.get();
        context.Epoch = HearingEpoch();

        if (mode == TrackPlayMode::Timeline)
        {
            context.HearTrack = &m_hearTimeline;
            heard = NotesPlayed(context, track, Wrap(fromUnwrapped), Wrap(toUnwrapped));
        }
        else if (mode == TrackPlayMode::Clip)
        {
            auto const clip = FindClip(*m_sequence, state->second.ClipId);

            if (clip == nullptr)
            {
                return;
            }

            // The clip launched on it, from where it was launched, as RenderMode plays it.
            Track launched{};
            launched.Id = track.Id;
            launched.Timeline.push_back(Placement{ state->second.ClipId, state->second.ClipStartUnwrapped, clip->Loop ? INT64_MAX / 4 : clip->Length });

            context.HearTrack = &m_hearLaunched;
            heard = NotesPlayed(context, launched, fromUnwrapped, toUnwrapped);
        }
    }

    uint64_t PlaybackEngine::HearingEpoch() const noexcept
    {
        // FNV-1a over where the loop has got to, and over what each track plays now, added up so
        // the map's order doesn't matter.
        auto const fnv = [](uint64_t value, uint64_t field) noexcept
        {
            for (int32_t i = 0; i < 8; ++i)
            {
                value ^= (field >> (i * 8)) & 0xFF;
                value *= 0x100000001B3ull;
            }

            return value;
        };

        auto epoch = fnv(fnv(0xCBF29CE484222325ull, static_cast<uint64_t>(m_segment.StartTick)), static_cast<uint64_t>(m_segment.UnwrappedStart));
        uint64_t tracks{ 0 };

        for (auto const& [id, state] : m_launch)
        {
            auto entry = fnv(0xCBF29CE484222325ull, static_cast<uint64_t>(state.Mode));
            entry = fnv(entry, static_cast<uint64_t>(state.ClipStartUnwrapped));

            for (auto const ch : id)
            {
                entry = fnv(entry, static_cast<uint64_t>(ch));
            }

            for (auto const ch : state.ClipId)
            {
                entry = fnv(entry, static_cast<uint64_t>(ch));
            }

            tracks += entry;
        }

        // Never 0, which means no playback.
        return fnv(epoch, tracks) | 1;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendRendered(Track const& track, DestinationInfo const& info, int64_t clampOffsAt, uint64_t now, std::vector<RenderedMessage>& messages)
    {
        auto const limit = now + LookAheadTicks();
        auto const leadMicroseconds = TrackLeadMicroseconds(track, info);
        auto const lead = leadMicroseconds * static_cast<int64_t>(m_clock.TicksPerSecond) / 1000000;

        // Where each note started, and how hard, by group, channel and note number, so its end
        // can't be sent ahead of its start.
        std::map<uint32_t, std::pair<uint64_t, uint16_t>> starts{};

        for (auto& message : messages)
        {
            message.Tick = PlayedTick(message, clampOffsAt);

            ApplyDestination(track.Destination, message.Words, message.WordCount);

            auto const timestamp = EarlierBy(TimestampAtTick(message.Tick), leadMicroseconds);
            auto const key = message.Words[0] & 0x0F0FFF00u;

            if (message.Kind == RenderedKind::NoteOff)
            {
                auto const start = starts.find(key);
                QueueNoteOff(track.Id, track.Destination.Endpoint, info.SpeaksMidi2, start != starts.end() ? start->second.first : 0,
                    timestamp, lead, message.Words.data(), message.WordCount, limit, start != starts.end() ? start->second.second : uint16_t{ 0 }, message.ReadsChords);
                continue;
            }

            if (message.Kind == RenderedKind::NoteOn)
            {
                // Intensity (design section 75), so what's recorded is what's heard. A note's end
                // keeps its number, so it still ends the note.
                if (track.FollowsIntensity && m_intensity != 100)
                {
                    ScaleNoteVelocity(message.Words.data(), message.WordCount, m_intensity);
                }

                // A MIDI 2.0 velocity is 16 bits; a MIDI 1.0 one is scaled up to match.
                auto const type = message.Words[0] >> 28;
                auto const velocity = type == 0x4 ? static_cast<uint16_t>(message.Words[1] >> 16)
                    : static_cast<uint16_t>((message.Words[0] & 0x7F) << 9);

                starts[key] = { timestamp, velocity };
            }

            SendTo(track.Destination.Endpoint, info.SpeaksMidi2, timestamp, message.Words.data(), message.WordCount);
            TapMessage(track, TimestampAtTick(message.Tick), message.Words.data(), message.WordCount);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetIntensity(int32_t percent)
    {
        std::scoped_lock guard{ m_lock };
        m_intensity = std::clamp(percent, 0, 150);
    }

    // ---------------------------------------------------------------- live transpose

    _Use_decl_annotations_
    void PlaybackEngine::SetTransposeAmount(uint64_t timestamp, int32_t amount, bool rightAway)
    {
        amount = std::clamp(amount, -MaximumLiveTranspose, MaximumLiveTranspose);

        std::scoped_lock guard{ m_lock };

        // Stopped, it's what the next Play starts with.
        if (!m_playing || !m_clock.Now)
        {
            ResetTransposeLocked(amount);
            return;
        }

        auto const now = m_clock.Now();
        auto const at = timestamp == 0 || timestamp > now ? now : timestamp;

        // A key pressed before this stretch of playback began counts from its start.
        auto const tick = at >= m_segment.StartTimestamp ? std::max(m_segment.StartTick, TickAtTimestamp(at)) : m_segment.StartTick;
        auto const when = rightAway ? TransposeTakesEffect::RightAway : m_transposeSettings.TakesEffect;

        // A bar line past the loop's end is where the loop goes round.
        auto const effect = std::min(TransposeTakesEffectAt(m_sequence != nullptr ? m_sequence->Meter : std::vector<MeterChange>{ MeterChange{} }, tick, when), SegmentEnd());
        auto const unwrapped = Unwrap(effect);

        // A later key replaces one still waiting.
        auto const previous = TransposeAt(unwrapped);
        std::erase_if(m_transposeChanges, [unwrapped](auto const& change) { return change.first >= unwrapped; });
        m_transposeChanges.emplace_back(unwrapped, amount);

        // A performance being recorded notes the change where it takes effect.
        if (m_tap != nullptr && m_sequence != nullptr && m_sequence->LiveTranspose && amount != previous)
        {
            std::erase_if(m_tapWaiting, [unwrapped](auto const& waiting)
            {
                return waiting.first >= unwrapped &&
                    (waiting.second.Marker == PerformanceMarkerKind::Transpose || waiting.second.Marker == PerformanceMarkerKind::TransposeSteps);
            });

            if (m_tapWaiting.size() < 256)
            {
                m_tapWaiting.emplace_back(unwrapped, TransposeMarker(amount, effect));
            }
        }

        // Keys hammered faster than the music plays: the oldest settle into where it started.
        constexpr size_t MaximumWaiting = 64;

        while (m_transposeChanges.size() > MaximumWaiting)
        {
            m_transposeBase = m_transposeChanges.front().second;
            m_transposeChanges.erase(m_transposeChanges.begin());
        }
    }

    _Use_decl_annotations_
    PerformanceEvent PlaybackEngine::TransposeMarker(int32_t amount, int64_t tick) const
    {
        PerformanceEvent marker{};
        marker.Kind = PerformanceEventKind::Marker;
        marker.Marker = PerformanceMarkerKind::Transpose;
        marker.Amount = amount;

        if (m_transposeSettings.Mode == TransposeMode::ScaleSteps && m_sequence != nullptr)
        {
            auto const scale = TransposeScaleAt(*m_sequence, tick);
            marker.Marker = PerformanceMarkerKind::TransposeSteps;
            marker.Amount = TransposeStepsForAmount(scale, m_transposeSettings.NoTransposeKey, amount);
        }

        return marker;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetTransposeSettings(LiveTransposeSettings const& settings)
    {
        std::scoped_lock guard{ m_lock };
        m_transposeSettings = settings;
    }

    int32_t PlaybackEngine::TransposeAmount() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return m_transposeBase;
        }

        auto const now = m_clock.Now();
        return now < m_segment.StartTimestamp ? TransposeAt(m_segment.UnwrappedStart) : TransposeAt(Unwrap(TickAtTimestamp(now)));
    }

    _Use_decl_annotations_
    void PlaybackEngine::ResetTransposeLocked(int32_t amount)
    {
        m_transposeBase = amount;
        m_transposeChanges.clear();
        m_transposedNotes.clear();
    }

    _Use_decl_annotations_
    int32_t PlaybackEngine::TransposeAt(int64_t unwrapped) const noexcept
    {
        auto amount = m_transposeBase;

        for (auto const& [at, changed] : m_transposeChanges)
        {
            if (at > unwrapped)
            {
                break;
            }

            amount = changed;
        }

        return amount;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextTransposeChange(int64_t afterUnwrapped, int64_t until) const noexcept
    {
        for (auto const& [at, changed] : m_transposeChanges)
        {
            if (at > afterUnwrapped)
            {
                return std::min(at, until);
            }
        }

        return until;
    }

    _Use_decl_annotations_
    bool PlaybackEngine::TransposesTrack(Track const& track) const noexcept
    {
        return m_playing && m_sequence != nullptr && m_sequence->LiveTranspose && track.Transpose && !track.IsFolder;
    }

    _Use_decl_annotations_
    void PlaybackEngine::MoveForLiveTranspose(std::wstring const& trackId, bool transposes, int32_t amount, std::vector<RenderedMessage>& messages)
    {
        auto sent = m_transposedNotes.find(trackId);

        // Nothing moved and nothing still sounding moved: as written.
        if (!transposes && (sent == m_transposedNotes.end() || sent->second.empty()))
        {
            return;
        }

        if (sent == m_transposedNotes.end())
        {
            sent = m_transposedNotes.emplace(trackId, std::unordered_map<uint32_t, uint8_t>{}).first;
        }

        auto& started = sent->second;

        // By scale steps (design section 70), each note counts the steps in the scale where it plays.
        auto const bySteps = transposes && amount != 0 && m_transposeSettings.Mode == TransposeMode::ScaleSteps && m_sequence != nullptr;
        auto const movedNumber = [&](uint8_t const number, int64_t const tick)
        {
            if (!bySteps)
            {
                return TransposeNoteNumber(number, amount);
            }

            auto const scale = TransposeScaleAt(*m_sequence, tick);
            return MoveNoteByScaleSteps(number, scale, TransposeStepsForAmount(scale, m_transposeSettings.NoTransposeKey, amount));
        };

        // A note's end comes out of the same render as its start, so each end goes to the number
        // its start was sent as, whatever the amount is by then. Oldest first, for a note started
        // again before it ended.
        std::unordered_map<uint32_t, std::vector<uint8_t>> ends{};

        for (auto& message : messages)
        {
            if (message.SkipsLiveTranspose)
            {
                continue;
            }

            auto const number = MessageNoteNumber(message.Words.data(), message.WordCount);

            if (!number.has_value())
            {
                continue;
            }

            auto const key = (message.Words[0] & 0x0F0F0000u) | (static_cast<uint32_t>(*number) << 8);
            auto moved = transposes ? movedNumber(*number, message.Tick) : *number;

            if (message.Kind == RenderedKind::NoteOn)
            {
                if (transposes)
                {
                    started[key] = moved;
                }
                else
                {
                    started.erase(key);
                }

                ends[key].push_back(moved);
            }
            else if (auto const end = ends.find(key); message.Kind == RenderedKind::NoteOff && end != ends.end() && !end->second.empty())
            {
                moved = end->second.front();
                end->second.erase(end->second.begin());
            }
            else if (auto const playing = started.find(key); playing != started.end())
            {
                // A per-note message, or an end whose start came earlier: the note that's sounding.
                moved = playing->second;
            }

            if (moved != *number)
            {
                SetMessageNoteNumber(message.Words.data(), message.WordCount, moved);
            }
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::QueueNoteOff(
        std::wstring const& trackId,
        EndpointRef const& endpoint,
        bool midi2,
        uint64_t onTimestamp,
        uint64_t offTimestamp,
        int64_t lead,
        uint32_t const* words,
        uint8_t wordCount,
        uint64_t limit,
        uint16_t velocity,
        bool readsChords)
    {
        if (endpoint.IsEmpty() || wordCount == 0)
        {
            return;
        }

        auto const translated = midi2 ? TranslateToMidi2(words, wordCount) : TranslateToMidi1(words, wordCount);

        if (translated.Count == 0)
        {
            return;
        }

        SoundingNote note{};
        note.TrackId = trackId;
        note.Endpoint = endpoint;
        note.OffWords[0] = translated.Messages[0][0];
        note.OffWords[1] = translated.Messages[0][1];
        note.WordCount = translated.WordCounts[0];
        note.OnTimestamp = onTimestamp;
        note.OffTimestamp = std::max(offTimestamp, onTimestamp + 1);
        note.Lead = lead;
        note.Velocity = velocity;
        note.ReadsChords = readsChords;

        if (note.OffTimestamp <= limit)
        {
            m_output.Send(note.Endpoint, note.OffTimestamp, note.OffWords, note.WordCount);
            ++m_counters.MessagesSent;
            note.HandedOver = true;
            TapNoteOff(note);
        }

        m_sounding.push_back(std::move(note));
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendDueNoteOffs(uint64_t limit)
    {
        for (auto& note : m_sounding)
        {
            if (!note.HandedOver && note.OffTimestamp <= limit)
            {
                m_output.Send(note.Endpoint, note.OffTimestamp, note.OffWords, note.WordCount);
                ++m_counters.MessagesSent;
                note.HandedOver = true;
                TapNoteOff(note);
            }
        }
    }

    // ---------------------------------------------------------------- record performance

    _Use_decl_annotations_
    void PlaybackEngine::SetPerformanceTap(std::shared_ptr<PerformanceTap> tap)
    {
        std::scoped_lock guard{ m_lock };

        if (tap == m_tap)
        {
            return;
        }

        auto const now = m_clock.Now ? m_clock.Now() : 0;

        // The one taken away ends now.
        if (m_tap != nullptr && m_playing)
        {
            PerformanceEvent stop{};
            stop.Kind = PerformanceEventKind::Stop;
            stop.Timestamp = now;
            m_tap->Add(std::move(stop));
        }

        m_tap = std::move(tap);
        m_tapWaiting.clear();
        m_tapFollowedBeatsPerMinute = 0;

        if (m_tap == nullptr || !m_playing || m_sequence == nullptr)
        {
            return;
        }

        // Turned on while playing: it starts now, with what each channel has by now, as if
        // playback had started here. What was already handed over isn't in it.
        auto const start = std::max(now, m_segment.StartTimestamp);

        PerformanceEvent event{};
        event.Kind = PerformanceEventKind::Start;
        event.Timestamp = start;
        TapEvent(std::move(event));

        auto const tick = start > m_segment.StartTimestamp ? std::max(m_segment.StartTick, TickAtTimestamp(start)) : m_segment.StartTick;
        TapStateAt(tick, start);
        TapAllChannels(start);

        // Tags and changes from here on, but not the ones already passed.
        m_tapUntil = std::max(m_tapUntil, tick);
    }

    _Use_decl_annotations_
    void PlaybackEngine::TapMessage(Track const& track, uint64_t beat, uint32_t const* words, uint8_t wordCount)
    {
        if (m_tap == nullptr || track.Destination.Endpoint.IsEmpty() || wordCount == 0 || wordCount > 4)
        {
            return;
        }

        PerformanceEvent event{};
        event.Kind = PerformanceEventKind::Message;
        event.Timestamp = beat;
        event.TrackId = track.Id;
        event.WordCount = wordCount;
        std::copy_n(words, wordCount, event.Words.begin());
        m_tap->Add(std::move(event));
    }

    _Use_decl_annotations_
    void PlaybackEngine::TapNoteOff(SoundingNote const& note)
    {
        // The metronome's clicks belong to no track and aren't recorded.
        if (m_tap == nullptr || note.TrackId.empty() || note.WordCount == 0)
        {
            return;
        }

        // At its beat: the time it was handed over with, plus what was taken off for the device.
        auto const beat = static_cast<int64_t>(note.OffTimestamp) + note.Lead;

        PerformanceEvent event{};
        event.Kind = PerformanceEventKind::Message;
        event.Timestamp = static_cast<uint64_t>(std::max<int64_t>(1, beat));
        event.TrackId = note.TrackId;
        event.WordCount = std::min<uint8_t>(note.WordCount, 2);
        std::copy_n(note.OffWords, event.WordCount, event.Words.begin());
        m_tap->Add(std::move(event));
    }

    _Use_decl_annotations_
    void PlaybackEngine::TapEvent(PerformanceEvent&& event)
    {
        if (m_tap != nullptr)
        {
            m_tap->Add(std::move(event));
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::TapStateAt(int64_t tick, uint64_t timestamp)
    {
        if (m_tap == nullptr || m_sequence == nullptr)
        {
            return;
        }

        PerformanceEvent tempo{};
        tempo.Kind = PerformanceEventKind::Tempo;
        tempo.Timestamp = timestamp;
        tempo.BeatsPerMinute = m_following && m_followTicksPerSecond > 0
            ? m_followTicksPerSecond * 60.0 / static_cast<double>(TicksPerQuarterNote)
            : m_tempo.BeatsPerMinuteAtTick(tick);
        m_tapFollowedBeatsPerMinute = tempo.BeatsPerMinute;
        m_tapFollowedPulse = m_followNextPulse;
        TapEvent(std::move(tempo));

        PerformanceEvent meter{};
        meter.Kind = PerformanceEventKind::Meter;
        meter.Timestamp = timestamp;
        meter.Meter = MeterAtTick(m_sequence->Meter.empty() ? std::vector<MeterChange>{ MeterChange{} } : m_sequence->Meter, tick);
        TapEvent(std::move(meter));

        if (m_sequence->Harmony.has_value())
        {
            KeyChange const* key{ nullptr };

            for (auto const& change : m_sequence->Harmony->Keys)
            {
                if (change.Tick > tick)
                {
                    break;
                }

                key = &change;
            }

            if (key == nullptr && !m_sequence->Harmony->Keys.empty())
            {
                key = &m_sequence->Harmony->Keys.front();
            }

            if (key != nullptr)
            {
                PerformanceEvent event{};
                event.Kind = PerformanceEventKind::Key;
                event.Timestamp = timestamp;
                event.Key = *key;
                TapEvent(std::move(event));
            }
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::TapAllChannels(uint64_t timestamp)
    {
        if (m_tap == nullptr || m_sequence == nullptr)
        {
            return;
        }

        auto const tick = timestamp > m_segment.StartTimestamp ? std::max(m_segment.StartTick, TickAtTimestamp(timestamp)) : m_segment.StartTick;
        auto passesLeft = MaximumRenderedPasses;

        ForEachTrack(*m_sequence, [this, tick, timestamp, &passesLeft](Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                SendStartup(track, 0, timestamp, false);

                auto const state = m_launch.find(track.Id);

                if (state == m_launch.end() || state->second.Mode == TrackPlayMode::Timeline)
                {
                    SendChase(track, tick, 0, timestamp, &passesLeft, false);
                }
            }

            return true;
        });
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepPerformance(uint64_t now)
    {
        if (m_tap == nullptr || m_sequence == nullptr)
        {
            return;
        }

        auto const horizon = PlanUntil(now + LookAheadTicks());
        auto const to = std::min(TickAtTimestamp(horizon), SegmentEnd());
        auto const from = m_tapUntil;

        if (to <= from)
        {
            return;
        }

        auto const inside = [from, to](int64_t tick) { return tick >= from && tick < to; };

        // The tempo map's changes, and a ramp a step every sixteenth note, as the clock outputs
        // do: the map as played, with any live tempo in it (design section 77). Following another
        // clock, the tempo comes from its pulses instead (FollowPulse).
        if (!m_following)
        {
            auto const& points = m_tempoPoints;

            for (size_t i = 0; i < points.size(); ++i)
            {
                auto const& point = points[i];

                if (point.RampToNext && i + 1 < points.size())
                {
                    constexpr int64_t Step = TicksPerQuarterNote / 4;
                    auto const end = points[i + 1].Tick;
                    auto first = std::max(point.Tick, from);
                    first = point.Tick + ((first - point.Tick + Step - 1) / Step) * Step;

                    for (auto at = first; at < std::min(end, to); at += Step)
                    {
                        PerformanceEvent tempo{};
                        tempo.Kind = PerformanceEventKind::Tempo;
                        tempo.Timestamp = TimestampAtTick(at);
                        tempo.BeatsPerMinute = m_tempo.BeatsPerMinuteAtTick(at);
                        TapEvent(std::move(tempo));
                    }
                }
                else if (inside(point.Tick))
                {
                    PerformanceEvent tempo{};
                    tempo.Kind = PerformanceEventKind::Tempo;
                    tempo.Timestamp = TimestampAtTick(point.Tick);
                    tempo.BeatsPerMinute = point.BeatsPerMinute;
                    TapEvent(std::move(tempo));
                }
            }
        }

        // Meter and key as written, where the music passes them. One where the music started
        // was put in by TapStateAt, and the recorder keeps only changes.
        for (auto const& change : m_sequence->Meter)
        {
            if (inside(change.Tick))
            {
                PerformanceEvent meter{};
                meter.Kind = PerformanceEventKind::Meter;
                meter.Timestamp = TimestampAtTick(change.Tick);
                meter.Meter = change;
                TapEvent(std::move(meter));
            }
        }

        if (m_sequence->Harmony.has_value())
        {
            for (auto const& key : m_sequence->Harmony->Keys)
            {
                if (inside(key.Tick))
                {
                    PerformanceEvent event{};
                    event.Kind = PerformanceEventKind::Key;
                    event.Timestamp = TimestampAtTick(key.Tick);
                    event.Key = key;
                    TapEvent(std::move(event));
                }
            }
        }

        // Each tag on the Tempo and meter track the music passes, the one it starts on included.
        for (auto const& tag : m_sequence->Tags)
        {
            if (inside(tag.Tick) && !tag.Text.empty())
            {
                PerformanceEvent marker{};
                marker.Kind = PerformanceEventKind::Marker;
                marker.Marker = PerformanceMarkerKind::Tag;
                marker.Timestamp = TimestampAtTick(tag.Tick);
                marker.Text = tag.Text;
                TapEvent(std::move(marker));
            }
        }

        // Scene launches and transpose changes, once the music gets to them.
        auto const toUnwrapped = Unwrap(to);

        for (auto it = m_tapWaiting.begin(); it != m_tapWaiting.end();)
        {
            if (it->first < toUnwrapped)
            {
                auto marker = std::move(it->second);
                marker.Timestamp = TimestampAtTick(std::max(m_segment.StartTick, Wrap(it->first)));
                TapEvent(std::move(marker));
                it = m_tapWaiting.erase(it);
            }
            else
            {
                ++it;
            }
        }

        m_tapUntil = to;
    }

    uint64_t PlaybackEngine::LookAheadTicks() const noexcept
    {
        return static_cast<uint64_t>(m_settings.LookAheadMicroseconds) * m_clock.TicksPerSecond / 1000000;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepMetronome(uint64_t now)
    {
        auto const& metronome = m_settings.Metronome;

        if (!metronome.Enabled || metronome.Endpoint.IsEmpty())
        {
            return;
        }

        auto const info = LookupDestination(metronome.Endpoint, metronome.Group);
        auto const lead = static_cast<int64_t>(static_cast<uint64_t>(info.OffsetMicroseconds) * m_clock.TicksPerSecond / 1000000);
        auto const horizon = PlanUntil(now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + info.OffsetMicroseconds) * m_clock.TicksPerSecond / 1000000);
        auto const horizonTick = std::min(TickAtTimestamp(horizon), SegmentEnd());
        auto const& meter = m_sequence->Meter;

        // The first beat at or after where the metronome got to.
        auto const position = BarPositionAtTick(meter, m_metronomeUntil);
        auto tick = m_metronomeUntil - position.TicksIntoBeat;

        if (position.TicksIntoBeat > 0)
        {
            tick += TicksPerBeat(MeterAtTick(meter, tick));
        }

        while (tick < horizonTick)
        {
            auto const beat = BarPositionAtTick(meter, tick);

            Note click{};
            click.Channel = metronome.Channel;
            click.Number = metronome.Note;
            click.Velocity = beat.Beat == 1 ? metronome.FirstBeatVelocity : metronome.OtherBeatVelocity;

            uint32_t words[2]{};
            BuildNoteOn(click, metronome.Group, words);
            auto const onAt = EarlierBy(TimestampAtTick(tick), info.OffsetMicroseconds);
            SendTo(metronome.Endpoint, info.SpeaksMidi2, onAt, words, 2);

            BuildNoteOff(click, metronome.Group, words);
            QueueNoteOff(std::wstring{}, metronome.Endpoint, info.SpeaksMidi2, onAt,
                EarlierBy(TimestampAtTick(tick + ClickTicks), info.OffsetMicroseconds), lead, words, 2, now + LookAheadTicks());

            tick += TicksPerBeat(MeterAtTick(meter, tick));
        }

        m_metronomeUntil = std::max(m_metronomeUntil, horizonTick);
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepClockOutputs(uint64_t now)
    {
        if (m_settings.ClockOutputs.empty())
        {
            return;
        }

        // Far enough ahead for the output that wants its pulses earliest.
        std::vector<int64_t> leads{};
        int64_t longest{ 0 };

        for (auto const& output : m_settings.ClockOutputs)
        {
            leads.push_back(ClockLeadMicroseconds(output));
            longest = std::max(longest, leads.back());
        }

        auto const horizon = PlanUntil(now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + static_cast<uint64_t>(longest)) * m_clock.TicksPerSecond / 1000000);
        auto const horizonTick = std::min(TickAtTimestamp(horizon), SegmentEnd());

        SendTempoChanges(m_clockUntil, horizonTick, leads);

        auto tick = ((m_clockUntil + TicksPerClock - 1) / TicksPerClock) * TicksPerClock;

        for (; tick < horizonTick; tick += TicksPerClock)
        {
            auto const base = TimestampAtTick(tick);

            for (size_t i = 0; i < m_settings.ClockOutputs.size(); ++i)
            {
                auto const& output = m_settings.ClockOutputs[i];

                if (output.SendClock)
                {
                    auto const pulse = SystemWord(output.Group, 0xF8);
                    m_output.Send(output.Endpoint, EarlierBy(base, leads[i]), &pulse, 1);
                }
            }
        }

        m_clockUntil = std::max(m_clockUntil, horizonTick);
    }

    // The tempo where a stretch starts, then each change in it, then once a beat through a ramp.
    _Use_decl_annotations_
    void PlaybackEngine::SendTempoChanges(int64_t fromTick, int64_t toTick, std::vector<int64_t> const& leads)
    {
        std::vector<size_t> outputs{};

        for (size_t i = 0; i < m_settings.ClockOutputs.size(); ++i)
        {
            auto const& output = m_settings.ClockOutputs[i];

            if (output.SendTempo && LookupDestination(output.Endpoint, output.Group).SpeaksMidi2)
            {
                outputs.push_back(i);
            }
        }

        if (outputs.empty() || m_sequence == nullptr)
        {
            return;
        }

        auto const send = [&](int64_t tick, double bpm)
        {
            if (!std::isnan(m_tempoSent) && std::abs(bpm - m_tempoSent) < 0.005)
            {
                return;
            }

            m_tempoSent = bpm;
            auto const base = TimestampAtTick(tick);

            for (auto const i : outputs)
            {
                uint32_t words[4]{};
                BuildSetTempo(bpm, m_settings.ClockOutputs[i].Group, words);

                // Ahead of the pulse at the same moment, so the pulses are read at the new tempo.
                m_output.Send(m_settings.ClockOutputs[i].Endpoint, EarlierBy(base, leads[i]) - 1, words, 4);
            }
        };

        if (m_following)
        {
            // A followed clock's pace wavers a little: only a real change is passed on.
            auto const bpm = m_followTicksPerSecond * 60.0 / static_cast<double>(TicksPerQuarterNote);

            if (bpm > 0 && (std::isnan(m_tempoSent) || std::abs(bpm - m_tempoSent) >= 0.25))
            {
                send(fromTick, std::round(bpm * 100.0) / 100.0);
            }

            return;
        }

        if (fromTick == m_segment.StartTick)
        {
            send(fromTick, m_tempo.BeatsPerMinuteAtTick(fromTick));
        }

        if (toTick <= fromTick)
        {
            return;
        }

        // As played, with any live tempo in it.
        auto const& points = m_tempoPoints;

        for (size_t i = 0; i < points.size(); ++i)
        {
            auto const& point = points[i];

            if (point.Tick >= toTick)
            {
                break;
            }

            if (point.Tick >= fromTick)
            {
                send(point.Tick, point.BeatsPerMinute);
            }

            if (point.RampToNext && i + 1 < points.size())
            {
                auto const rampEnd = std::min(points[i + 1].Tick, toTick);
                auto const first = std::max(fromTick, point.Tick + 1);
                auto beat = point.Tick + ((first - point.Tick + TicksPerQuarterNote - 1) / TicksPerQuarterNote) * TicksPerQuarterNote;

                for (; beat < rampEnd; beat += TicksPerQuarterNote)
                {
                    send(beat, m_tempo.BeatsPerMinuteAtTick(beat));
                }
            }
        }
    }

    // Tells each time code output where playback is at this moment, with a full frame message,
    // and carries on from the next whole group of eight quarter frames.
    _Use_decl_annotations_
    void PlaybackEngine::LocateTimeCode(uint64_t timestamp)
    {
        auto const& outputs = m_settings.TimeCodeOutputs;
        m_timeCodeNext.assign(outputs.size(), 0);

        auto const seconds = std::max({ 0.0, m_segment.StartSeconds, SecondsAtTimestamp(timestamp) });

        for (size_t i = 0; i < outputs.size(); ++i)
        {
            auto const quarter = midiapp::SecondsPerFrame(outputs[i].Rate) / midiapp::MidiTimeCodeQuarterFramesPerFrame;

            // A receiver puts a time code together from eight quarter frames, so they always
            // start a group of eight on the same frames, counted from the top of the sequence.
            constexpr uint64_t pieces = midiapp::MidiTimeCodePiecesPerSequence;
            auto const next = static_cast<uint64_t>(std::ceil(seconds / quarter - 1e-6));
            m_timeCodeNext[i] = (next + pieces - 1) / pieces * pieces;

            // Just ahead of the first quarter frame, so the receiver knows where it is first.
            SendFullFrame(outputs[i], EarlierBy(timestamp, TimeCodeLeadMicroseconds(outputs[i])) - 1, seconds);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SendFullFrame(TimeCodeOutput const& output, uint64_t timestamp, double seconds)
    {
        auto const frames = static_cast<uint64_t>(std::floor(std::max(0.0, seconds) / midiapp::SecondsPerFrame(output.Rate) + 1e-6));
        auto const position = midiapp::PositionAfterFrames(output.Start, output.Rate, frames);

        std::array<uint8_t, midiapp::MidiTimeCodeFullFramePayloadSize> payload{};
        midiapp::FillFullFramePayload(position, output.Rate, payload.data());

        // Eight bytes don't fit one system exclusive packet: a start with six, then an end with two.
        auto const group = static_cast<uint32_t>(output.Group & 0x0F) << 24;

        uint32_t const first[2]{
            0x30160000u | group | (static_cast<uint32_t>(payload[0]) << 8) | payload[1],
            (static_cast<uint32_t>(payload[2]) << 24) | (static_cast<uint32_t>(payload[3]) << 16) | (static_cast<uint32_t>(payload[4]) << 8) | payload[5] };

        uint32_t const second[2]{
            0x30320000u | group | (static_cast<uint32_t>(payload[6]) << 8) | payload[7],
            0 };

        m_output.Send(output.Endpoint, timestamp, first, 2);
        m_output.Send(output.Endpoint, timestamp, second, 2);
    }

    _Use_decl_annotations_
    void PlaybackEngine::SweepTimeCodeOutputs(uint64_t now)
    {
        auto const& outputs = m_settings.TimeCodeOutputs;

        if (outputs.empty())
        {
            m_timeCodeNext.clear();
            return;
        }

        auto const from = std::max(now, m_segment.StartTimestamp);
        auto const horizonFor = [this, now](TimeCodeOutput const& output)
        {
            auto const lead = std::max<int64_t>(TimeCodeLeadMicroseconds(output), 0);
            return SecondsAtTimestamp(PlanUntil(now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + static_cast<uint64_t>(lead)) * m_clock.TicksPerSecond / 1000000));
        };

        // The outputs changed, or the time on the wall jumped (a tempo change before the
        // playhead). Each receiver is told where it is now, rather than rushed or stalled to
        // catch up.
        auto relocate = m_timeCodeNext.size() != outputs.size();

        for (size_t i = 0; i < outputs.size() && !relocate; ++i)
        {
            auto const frame = midiapp::SecondsPerFrame(outputs[i].Rate);
            auto const next = static_cast<double>(m_timeCodeNext[i]) * frame / midiapp::MidiTimeCodeQuarterFramesPerFrame;

            relocate = next + frame < m_segment.StartSeconds || next > std::max(horizonFor(outputs[i]), m_segment.StartSeconds) + frame * 3;
        }

        if (relocate)
        {
            LocateTimeCode(from);
        }

        auto const end = SegmentEnd();
        auto const endSeconds = end == INT64_MAX ? std::numeric_limits<double>::infinity() : m_tempo.SecondsAtTick(end);
        auto const ticksPerSecond = static_cast<double>(m_clock.TicksPerSecond);

        for (size_t i = 0; i < outputs.size(); ++i)
        {
            auto const& output = outputs[i];
            auto const lead = TimeCodeLeadMicroseconds(output);
            auto const quarter = midiapp::SecondsPerFrame(output.Rate) / midiapp::MidiTimeCodeQuarterFramesPerFrame;
            auto const limit = std::min(horizonFor(output), endSeconds);
            auto& next = m_timeCodeNext[i];

            for (; static_cast<double>(next) * quarter < limit; ++next)
            {
                // Each group of eight spells out the frame it started on.
                auto const piece = static_cast<uint8_t>(next % midiapp::MidiTimeCodePiecesPerSequence);
                auto const position = midiapp::PositionAfterFrames(output.Start, output.Rate, (next - piece) / midiapp::MidiTimeCodeQuarterFramesPerFrame);
                auto const word = SystemWord(output.Group, 0xF1, midiapp::QuarterFrameDataByte(position, output.Rate, piece));
                auto const offset = std::max(0.0, static_cast<double>(next) * quarter - m_segment.StartSeconds) * ticksPerSecond;

                m_output.Send(output.Endpoint, EarlierBy(m_segment.StartTimestamp + static_cast<uint64_t>(std::llround(offset)), lead), &word, 1);
            }
        }
    }

    void PlaybackEngine::Sweep()
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || m_sequence == nullptr || !m_clock.Now)
        {
            return;
        }

        ++m_counters.Sweeps;

        auto const now = m_clock.Now();

        // The followed clock has gone quiet. Playback stops, rather than run on at a guess, unless
        // it's been chosen to keep the pace the pulses last set.
        if (m_following && m_followRunning && now > m_followLastPulse + FollowPatience() && !(m_followKeepingOn && m_settings.FollowKeepsPlaying))
        {
            if (m_settings.FollowKeepsPlaying && m_followAnchored && m_followPace.PulseInterval() > 0)
            {
                m_followKeepingOn = true;
                m_followFreeRunning = true;
            }
            else
            {
                m_followRunning = false;
                StopLocked();
                return;
            }
        }

        // A pulse half a pulse late may be the clock stopping. When playback is to keep going
        // then, planning goes on at the pace without waiting for it, so there's no gap to make up
        // if the clock has stopped. A pulse that does come places the music again.
        if (!m_settings.FollowKeepsPlaying)
        {
            m_followFreeRunning = false;
        }
        else if (m_following && m_followRunning && m_followAnchored && !m_followFreeRunning)
        {
            auto const interval = m_followPace.PulseInterval();
            m_followFreeRunning = interval > 0 && now > m_followLastPulse + interval + interval / 2;
        }

        // A scene's Then due soon is queued before anything plays past it.
        FireSceneThenIfDue(now);
        WrapLoopIfDue(now);
        FireSceneThenIfDue(now);

        bool anySolo{ false };

        ForEachTrack(*m_sequence, [&anySolo](Track const& track, size_t)
        {
            anySolo = anySolo || track.Soloed;
            return !anySolo;
        });

        // Ends now due go first, so each lands ahead of a new note of the same pitch at its time.
        SendDueNoteOffs(now + LookAheadTicks());

        SweepTracks(m_sequence->Tracks, now, anySolo, false, false);
        SweepPerformance(now);
        SweepMetronome(now);
        SweepClockOutputs(now);
        SweepTimeCodeOutputs(now);

        // Live transpose changes played long ago settle into the amount, so the list stays short.
        if (now >= m_segment.StartTimestamp)
        {
            auto const settled = Unwrap(TickAtTimestamp(now)) - TicksPerQuarterNote * 8;

            while (!m_transposeChanges.empty() && m_transposeChanges.front().first <= settled)
            {
                m_transposeBase = m_transposeChanges.front().second;
                m_transposeChanges.erase(m_transposeChanges.begin());
            }

            // Chords from the keyboard the same way.
            while (!m_liveChordChanges.empty() && m_liveChordChanges.front().AtUnwrapped <= settled)
            {
                m_liveChordBase = std::move(m_liveChordChanges.front());
                m_liveChordChanges.erase(m_liveChordChanges.begin());
            }
        }

        // Notes that have ended don't need ending again. They stay a little longer, so a short one
        // between two of the mixer's looks still shows on its meter.
        auto const hold = MeterHoldMicroseconds * m_clock.TicksPerSecond / 1000000;
        std::erase_if(m_sounding, [now, hold](SoundingNote const& note)
        {
            return note.HandedOver && static_cast<int64_t>(note.OffTimestamp) + note.Lead + static_cast<int64_t>(hold) <= static_cast<int64_t>(now);
        });
    }

    _Use_decl_annotations_
    std::vector<std::pair<std::wstring, float>> PlaybackEngine::HeldNoteLevels(uint64_t from, uint64_t to) const
    {
        std::vector<std::pair<std::wstring, float>> levels{};
        std::scoped_lock guard{ m_lock };

        for (auto const& note : m_sounding)
        {
            // The device gets each message its offset early, so it sounds on time; this is when.
            auto const on = static_cast<uint64_t>(std::max<int64_t>(0, static_cast<int64_t>(note.OnTimestamp) + note.Lead));
            auto const off = static_cast<uint64_t>(std::max<int64_t>(0, static_cast<int64_t>(note.OffTimestamp) + note.Lead));

            if (note.TrackId.empty() || note.Velocity == 0 || on >= to || off <= from)
            {
                continue;
            }

            auto const level = static_cast<float>(note.Velocity) / 65535.0f;
            auto const found = std::find_if(levels.begin(), levels.end(), [&note](auto const& entry) { return entry.first == note.TrackId; });

            if (found == levels.end())
            {
                levels.emplace_back(note.TrackId, level);
            }
            else
            {
                found->second = std::max(found->second, level);
            }
        }

        return levels;
    }

    _Use_decl_annotations_
    void PlaybackEngine::WrapLoopIfDue(uint64_t now)
    {
        for (int guard = 0; guard < 16; ++guard)
        {
            if (!m_settings.LoopEnabled || m_following || m_segment.StartTick >= m_settings.LoopEnd)
            {
                return;
            }

            // The furthest ahead anything is handed over.
            auto const offset = LongestLeadMicroseconds();

            auto const loopEndTimestamp = TimestampAtTick(m_settings.LoopEnd);
            auto const horizon = now + (static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + offset) * m_clock.TicksPerSecond / 1000000;

            if (horizon < loopEndTimestamp)
            {
                return;
            }

            // Everything up to the loop's end goes out first, then playback carries on from its start.
            bool anySolo{ false };

            ForEachTrack(*m_sequence, [&anySolo](Track const& track, size_t)
            {
                anySolo = anySolo || track.Soloed;
                return !anySolo;
            });

            SendDueNoteOffs(loopEndTimestamp + LookAheadTicks());
            SweepTracks(m_sequence->Tracks, loopEndTimestamp, anySolo, false, false);
            SweepPerformance(loopEndTimestamp);
            SweepMetronome(loopEndTimestamp);
            SweepClockOutputs(loopEndTimestamp);
            SweepTimeCodeOutputs(loopEndTimestamp);

            // A note whose end is still waiting, such as one started before the loop was turned
            // on, ends at the loop's end too.
            for (auto& note : m_sounding)
            {
                if (!note.HandedOver)
                {
                    auto const shifted = static_cast<int64_t>(loopEndTimestamp) - note.Lead;
                    auto const end = shifted > 0 ? static_cast<uint64_t>(shifted) : uint64_t{ 1 };
                    note.OffTimestamp = std::max(std::min(note.OffTimestamp, end), note.OnTimestamp + 1);
                }
            }

            SendDueNoteOffs(loopEndTimestamp);

            // The stretch keeps the tempo map it played with, which a live tempo may change next.
            m_history.push_back(m_segment);
            m_history.back().Tempo = std::make_shared<TempoMap const>(m_tempo);

            if (m_history.size() > 8)
            {
                m_history.erase(m_history.begin());
            }

            Segment next{};
            next.StartTick = m_settings.LoopStart;
            next.StartTimestamp = loopEndTimestamp;
            next.UnwrappedStart = m_segment.UnwrappedStart + (m_settings.LoopEnd - m_segment.StartTick);
            m_segment = next;

            // A live tempo carries on round the loop (design section 77).
            RebuildTempoLocked();
            m_segment.StartSeconds = m_tempo.SecondsAtTick(m_settings.LoopStart);

            m_renderedUntil.clear();
            m_metronomeUntil = m_settings.LoopStart;
            m_clockUntil = m_settings.LoopStart;

            // A performance being recorded carries straight on, with the tempo, meter and key the
            // loop's start has.
            m_tapUntil = m_settings.LoopStart;
            TapStateAt(m_settings.LoopStart, loopEndTimestamp);

            // A device following the clock is told where the loop went back to, before its next
            // pulse. Start and stop aren't sent: those would make it start again from the top.
            for (auto const& output : m_settings.ClockOutputs)
            {
                if (output.SendSongPosition)
                {
                    auto const position = std::min<int64_t>(m_settings.LoopStart / TicksPerSongPositionBeat, 0x3FFF);
                    auto const pointer = SystemWord(output.Group, 0xF2, static_cast<uint8_t>(position & 0x7F), static_cast<uint8_t>(position >> 7));
                    m_output.Send(output.Endpoint, EarlierBy(loopEndTimestamp, ClockLeadMicroseconds(output)) - 1, &pointer, 1);
                }
            }

            // Time code goes back with the music.
            LocateTimeCode(loopEndTimestamp);

            ++m_counters.LoopPasses;
        }
    }

    int64_t PlaybackEngine::FurthestRendered() const noexcept
    {
        auto furthest = m_segment.StartTick;

        if (m_playing && m_clock.Now)
        {
            auto const ahead = m_clock.Now() + static_cast<uint64_t>(m_settings.LookAheadMicroseconds) * m_clock.TicksPerSecond / 1000000;
            furthest = std::max(furthest, TickAtTimestamp(ahead));
        }

        for (auto const& [id, until] : m_renderedUntil)
        {
            furthest = std::max(furthest, until);
        }

        return furthest;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::QuantizePoint(LaunchQuantize quantize) const
    {
        // Nothing already handed over can change, so the earliest a launch can land is just past it.
        auto const earliest = m_playing ? FurthestRendered() : m_segment.StartTick;
        auto point = earliest;

        if (quantize < 0 && m_sequence != nullptr)
        {
            auto const bars = -quantize;
            auto const position = BarPositionAtTick(m_sequence->Meter, earliest);
            auto const onBar = position.Beat == 1 && position.TicksIntoBeat == 0;
            auto bar = position.Bar + (onBar ? 0 : 1);

            if (bars > 1)
            {
                bar = ((bar - 1 + bars - 1) / bars) * bars + 1;
            }

            point = TickAtBar(m_sequence->Meter, bar);
        }
        else if (quantize > 0)
        {
            point = ((earliest + quantize - 1) / quantize) * quantize;
        }

        // Past the loop's end, the next thing that plays is the loop's start.
        if (point >= SegmentEnd())
        {
            point = SegmentEnd();
        }

        return Unwrap(point);
    }

    _Use_decl_annotations_
    void PlaybackEngine::QueueLaunch(std::wstring const& trackId, TrackPlayMode mode, std::wstring const& clipId, LaunchQuantize quantize, int32_t slot)
    {
        auto& state = m_launch[trackId];

        if (!m_playing)
        {
            state.Mode = mode;
            state.ClipId = clipId;
            state.Slot = slot;
            state.ClipStartUnwrapped = m_segment.StartTick;
            state.Pending = false;
            return;
        }

        state.Pending = true;
        state.PendingMode = mode;
        state.PendingClipId = clipId;
        state.PendingSlot = slot;
        state.PendingAtUnwrapped = QuantizePoint(quantize);
    }

    _Use_decl_annotations_
    void PlaybackEngine::LaunchClip(std::wstring const& trackId, std::wstring const& clipId, LaunchQuantize quantize, int32_t slot)
    {
        int64_t startFrom{ -1 };

        {
            std::scoped_lock guard{ m_lock };

            if (m_sequence == nullptr || trackId.empty() || clipId.empty())
            {
                return;
            }

            if (!m_playing && !m_following)
            {
                // Launching while stopped starts playback, with this clip from its beginning.
                startFrom = m_segment.StartTick;
            }

            QueueLaunch(trackId, TrackPlayMode::Clip, clipId, quantize, slot);
        }

        if (startFrom >= 0)
        {
            Play(startFrom);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::LaunchScene(std::vector<SceneLaunch> const& launches, LaunchQuantize quantize, int32_t slot, std::wstring const& sceneName)
    {
        int64_t startFrom{ -1 };

        {
            std::scoped_lock guard{ m_lock };

            if (m_sequence == nullptr)
            {
                return;
            }

            auto const launchesAClip = std::any_of(launches.begin(), launches.end(),
                [](SceneLaunch const& launch) { return !launch.TrackId.empty() && !launch.ClipId.empty(); });

            // Queued before playback starts, so they all start with it, not one now and the rest
            // at the next launch point.
            if (launchesAClip && !m_playing && !m_following)
            {
                startFrom = m_segment.StartTick;
            }

            // A performance being recorded notes the scene where it takes over: the launch point
            // while playing, or the start for one that starts playback.
            if (m_tap != nullptr && m_tapWaiting.size() < 256)
            {
                PerformanceEvent marker{};
                marker.Kind = PerformanceEventKind::Marker;
                marker.Marker = PerformanceMarkerKind::Scene;
                marker.Amount = slot;
                marker.Text = sceneName;
                m_tapWaiting.emplace_back(m_playing ? QuantizePoint(quantize) : m_segment.UnwrappedStart, std::move(marker));
            }

            for (auto const& launch : launches)
            {
                if (!launch.TrackId.empty())
                {
                    auto const stops = launch.ClipId.empty();
                    QueueLaunch(launch.TrackId, stops ? TrackPlayMode::Stopped : TrackPlayMode::Clip, launch.ClipId, quantize, stops ? -1 : slot);
                }
            }

            // Its Then takes over from the last scene's, counting from where it takes over, or
            // from Play.
            FollowSceneLocked(slot, m_playing, m_playing ? QuantizePoint(quantize) : 0);
        }

        if (startFrom >= 0)
        {
            Play(startFrom);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::StopTrack(std::wstring const& trackId, LaunchQuantize quantize)
    {
        std::scoped_lock guard{ m_lock };

        if (!trackId.empty())
        {
            QueueLaunch(trackId, TrackPlayMode::Stopped, std::wstring{}, quantize, -1);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::ReturnToTimeline(std::wstring const& trackId, LaunchQuantize quantize)
    {
        std::scoped_lock guard{ m_lock };

        if (!trackId.empty())
        {
            QueueLaunch(trackId, TrackPlayMode::Timeline, std::wstring{}, quantize, -1);
            return;
        }

        // Every track back to the timeline: no scene plays, so no Then is waiting.
        m_sceneFollow = SceneFollow{};

        std::vector<std::wstring> ids{};

        for (auto const& [id, state] : m_launch)
        {
            if (state.Mode != TrackPlayMode::Timeline || state.Pending)
            {
                ids.push_back(id);
            }
        }

        for (auto const& id : ids)
        {
            QueueLaunch(id, TrackPlayMode::Timeline, std::wstring{}, quantize, -1);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::QueueLaunchAt(std::wstring const& trackId, TrackPlayMode mode, std::wstring const& clipId, int64_t unwrappedTick, int32_t slot)
    {
        if (!m_playing)
        {
            QueueLaunch(trackId, mode, clipId, 0, slot);
            return;
        }

        auto& state = m_launch[trackId];
        state.Pending = true;
        state.PendingMode = mode;
        state.PendingClipId = clipId;
        state.PendingSlot = slot;
        state.PendingAtUnwrapped = std::max(unwrappedTick, Unwrap(FurthestRendered()));
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextLaunchPoint(LaunchQuantize quantize) const
    {
        std::scoped_lock guard{ m_lock };
        return QuantizePoint(quantize);
    }

    _Use_decl_annotations_
    void PlaybackEngine::LaunchClipAt(std::wstring const& trackId, std::wstring const& clipId, int64_t unwrappedTick, int32_t slot)
    {
        std::scoped_lock guard{ m_lock };

        if (!trackId.empty() && !clipId.empty())
        {
            QueueLaunchAt(trackId, TrackPlayMode::Clip, clipId, unwrappedTick, slot);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::StopTrackAt(std::wstring const& trackId, int64_t unwrappedTick)
    {
        std::scoped_lock guard{ m_lock };

        if (!trackId.empty())
        {
            QueueLaunchAt(trackId, TrackPlayMode::Stopped, std::wstring{}, unwrappedTick, -1);
        }
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::UnwrappedTickAtTime(uint64_t timestamp) const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing)
        {
            return -1;
        }

        // The stretch of playback the moment fell in. Unlike TickAtTime, a moment just before a
        // stretch began isn't held at its start: unwrapped ticks run on across a loop.
        auto segment = &m_segment;

        if (timestamp < m_segment.StartTimestamp)
        {
            for (auto it = m_history.rbegin(); it != m_history.rend(); ++it)
            {
                if (timestamp >= it->StartTimestamp)
                {
                    segment = &*it;
                    break;
                }
            }
        }

        auto const elapsed = timestamp >= segment->StartTimestamp
            ? static_cast<double>(timestamp - segment->StartTimestamp)
            : -static_cast<double>(segment->StartTimestamp - timestamp);

        auto const& tempo = segment->Tempo != nullptr ? *segment->Tempo : m_tempo;
        auto const tick = tempo.TickAtSeconds(segment->StartSeconds + elapsed / static_cast<double>(m_clock.TicksPerSecond));
        return segment->UnwrappedStart + (tick - segment->StartTick);
    }

    // ---------------------------------------------------------------- following another clock

    _Use_decl_annotations_
    void PlaybackEngine::SetFollowing(bool following)
    {
        std::scoped_lock guard{ m_lock };

        if (m_following == following)
        {
            return;
        }

        // The music can't change whose clock it keeps to part way through.
        StopLocked();

        // Another device's clock sets the tempo, so Half tempo and Double tempo end too.
        m_liveTempo = LiveTempo{};
        RebuildTempoLocked();

        m_following = following;
        m_followPace = midiapp::ClockFollower{};
        m_followRunning = false;
        m_followNextPulse = 0;
        m_followLastPulse = 0;
        m_followLastHeard = 0;
        m_followTicksPerSecond = 0;
        m_followFreeRunning = false;
        m_followKeepingOn = false;
    }

    bool PlaybackEngine::IsFollowing() const
    {
        std::scoped_lock guard{ m_lock };
        return m_following;
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowPulse(uint64_t timestamp)
    {
        auto first{ false };

        {
            std::scoped_lock guard{ m_lock };

            if (!m_following)
            {
                return;
            }

            m_followPace.Pulse(timestamp);
            m_followLastHeard = timestamp;

            if (!m_followRunning)
            {
                return;
            }

            // Pulses coming again after playback kept going without them: the music is where
            // it's got to, to the nearest pulse, and keeps to them from there.
            if (m_followKeepingOn && m_playing && m_followTicksPerSecond > 0)
            {
                auto const elapsed = static_cast<double>(timestamp) - static_cast<double>(m_segment.StartTimestamp);
                auto const exact = static_cast<double>(m_segment.StartTick) + elapsed / static_cast<double>(m_clock.TicksPerSecond) * m_followTicksPerSecond;
                m_followNextPulse = static_cast<uint64_t>(std::max<long long>(0, std::llround(exact / static_cast<double>(TicksPerClock))));
            }

            m_followKeepingOn = false;
            m_followFreeRunning = false;

            auto const tick = static_cast<int64_t>(m_followNextPulse++) * TicksPerClock;
            m_followLastPulse = timestamp;

            if (!m_playing)
            {
                return;
            }

            // The music is exactly here at this pulse, and moves on at the pulses' pace. The time
            // on the wall carries on, so time code doesn't jump.
            auto const seconds = SecondsAtTimestamp(timestamp);

            m_followTicksPerSecond = static_cast<double>(TicksPerClock) * static_cast<double>(m_clock.TicksPerSecond) / static_cast<double>(FollowedPulseInterval(tick));
            m_segment.StartTick = tick;
            m_segment.StartTimestamp = timestamp;
            m_segment.StartSeconds = seconds;
            m_segment.UnwrappedStart = tick;
            m_history.clear();

            // A performance being recorded gets the followed tempo as it changes, at most once a
            // beat, so a clock that wavers doesn't fill the file with tempo changes.
            if (m_tap != nullptr)
            {
                auto const bpm = m_followTicksPerSecond * 60.0 / static_cast<double>(TicksPerQuarterNote);

                if (std::abs(bpm - m_tapFollowedBeatsPerMinute) >= 0.1 && m_followNextPulse >= m_tapFollowedPulse + midiapp::MidiClocksPerBeat)
                {
                    PerformanceEvent tempo{};
                    tempo.Kind = PerformanceEventKind::Tempo;
                    tempo.Timestamp = timestamp;
                    tempo.BeatsPerMinute = bpm;
                    TapEvent(std::move(tempo));

                    m_tapFollowedBeatsPerMinute = bpm;
                    m_tapFollowedPulse = m_followNextPulse;
                }
            }

            first = !m_followAnchored;
            m_followAnchored = true;
        }

        // The first pulse says where the music starts: what's due there goes now, not at the next sweep.
        if (first)
        {
            Sweep();
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowStart(uint64_t timestamp)
    {
        {
            std::scoped_lock guard{ m_lock };

            if (!m_following)
            {
                return;
            }

            m_followRunning = true;
            m_followNextPulse = 0;

            if (!StartFollowedLocked(0, timestamp, false))
            {
                return;
            }
        }

        Sweep();
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowContinue(uint64_t timestamp)
    {
        {
            std::scoped_lock guard{ m_lock };

            if (!m_following || (m_followRunning && m_playing))
            {
                return;
            }

            m_followRunning = true;

            if (!StartFollowedLocked(static_cast<int64_t>(m_followNextPulse) * TicksPerClock, timestamp, false))
            {
                return;
            }
        }

        Sweep();
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowStop(uint64_t)
    {
        std::scoped_lock guard{ m_lock };

        if (m_following)
        {
            m_followRunning = false;
            StopLocked();
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowSongPosition(uint64_t timestamp, uint32_t sixteenths)
    {
        auto jumped = false;

        {
            std::scoped_lock guard{ m_lock };

            if (!m_following)
            {
                return;
            }

            auto const position = std::min<uint32_t>(sixteenths, 0x3FFF);
            auto const tick = static_cast<int64_t>(position) * TicksPerSongPositionBeat;
            m_followNextPulse = static_cast<uint64_t>(position) * midiapp::MidiClocksPerSongPositionStep;

            if (m_playing && m_followRunning)
            {
                // Somewhere else while playing, such as another sequencer's loop going round.
                jumped = StartFollowedLocked(tick, timestamp, true);
            }
            else if (!m_playing)
            {
                m_segment.StartTick = tick;
                m_segment.UnwrappedStart = tick;
            }
        }

        if (jumped)
        {
            Sweep();
        }
    }

    double PlaybackEngine::FollowedBeatsPerMinute() const
    {
        std::scoped_lock guard{ m_lock };

        auto const interval = m_followPace.PulseInterval();

        if (!m_following || interval == 0 || !m_clock.Now || m_clock.Now() > m_followLastHeard + FollowPatience())
        {
            return 0;
        }

        return 60.0 * static_cast<double>(m_clock.TicksPerSecond) / (static_cast<double>(interval) * midiapp::MidiClocksPerBeat);
    }

    double PlaybackEngine::KeptBeatsPerMinute() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_following || !m_followKeepingOn || !m_playing)
        {
            return 0;
        }

        return m_followTicksPerSecond * 60.0 / static_cast<double>(TicksPerQuarterNote);
    }

    _Use_decl_annotations_
    void PlaybackEngine::PressKey(std::wstring const& trackId, uint8_t number, uint16_t velocity)
    {
        std::scoped_lock guard{ m_lock };
        m_keys[trackId].Press(number, velocity);
    }

    _Use_decl_annotations_
    void PlaybackEngine::ReleaseKey(std::wstring const& trackId, uint8_t number)
    {
        std::scoped_lock guard{ m_lock };

        if (auto const found = m_keys.find(trackId); found != m_keys.end())
        {
            found->second.Release(number);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::ForgetKeys(std::wstring const& trackId)
    {
        std::scoped_lock guard{ m_lock };
        m_keys.erase(trackId);
        m_arpeggiating.erase(trackId);
    }

    _Use_decl_annotations_
    std::vector<HeldNote> PlaybackEngine::KeysHeld(std::wstring const& trackId, bool latched) const
    {
        std::scoped_lock guard{ m_lock };

        if (auto const found = m_keys.find(trackId); found != m_keys.end())
        {
            return latched ? found->second.Latched : found->second.Held;
        }

        return {};
    }

    _Use_decl_annotations_
    bool PlaybackEngine::IsArpeggiating(std::wstring const& trackId) const
    {
        std::scoped_lock guard{ m_lock };
        return m_arpeggiating.contains(trackId);
    }

    std::vector<ArpeggiatedNote> PlaybackEngine::TakeArpeggiated()
    {
        std::vector<ArpeggiatedNote> taken{};

        std::scoped_lock guard{ m_lock };
        taken.swap(m_arpeggiated);
        return taken;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetRecordedTracks(std::unordered_set<std::wstring> trackIds)
    {
        std::scoped_lock guard{ m_lock };
        m_recorded = std::move(trackIds);

        if (m_recorded.empty())
        {
            m_played.clear();
        }
    }

    std::vector<ArpeggiatedNote> PlaybackEngine::TakePlayed()
    {
        std::vector<ArpeggiatedNote> taken{};

        std::scoped_lock guard{ m_lock };
        taken.swap(m_played);
        return taken;
    }

    // The first pulse after Start or Continue is where the music starts, and the one after a song
    // position is where it says. It hasn't come yet, so the music starts where it's due: a pulse
    // after the last one, or a pulse after this message when the clock wasn't already running.
    _Use_decl_annotations_
    bool PlaybackEngine::StartFollowedLocked(int64_t tick, uint64_t timestamp, bool jumping)
    {
        auto const known = m_followPace.PulseInterval() > 0;
        auto const interval = FollowedPulseInterval(tick);
        auto const next = m_followLastHeard != 0 && m_followLastHeard + interval > timestamp ? m_followLastHeard + interval : timestamp + interval;

        m_followTicksPerSecond = static_cast<double>(TicksPerClock) * static_cast<double>(m_clock.TicksPerSecond) / static_cast<double>(interval);
        m_followAnchored = false;
        m_followFreeRunning = false;
        m_followKeepingOn = false;

        // Without the pace, a guess would put the downbeat in the wrong place: nothing is planned
        // until the first pulse says where it is.
        m_followLastPulse = known ? next - interval : timestamp - std::min(timestamp, 2 * interval);

        return StartLocked(tick, next, jumping);
    }

    // The followed clock's pace, in clock ticks a pulse. Until two pulses have come, the
    // sequence's own tempo is the best guess.
    _Use_decl_annotations_
    uint64_t PlaybackEngine::FollowedPulseInterval(int64_t tick) const noexcept
    {
        if (auto const measured = m_followPace.PulseInterval(); measured > 0)
        {
            return measured;
        }

        auto const bpm = std::max(1.0, m_tempo.BeatsPerMinuteAtTick(std::max<int64_t>(0, tick)));
        return std::max<uint64_t>(1, static_cast<uint64_t>(std::llround(60.0 * static_cast<double>(m_clock.TicksPerSecond) / (bpm * midiapp::MidiClocksPerBeat))));
    }

    // How long the followed clock can go quiet before playback stops: eight pulses, and at least
    // three tenths of a second.
    uint64_t PlaybackEngine::FollowPatience() const noexcept
    {
        return std::max(m_followPace.PulseInterval() * 8, m_clock.TicksPerSecond * 3 / 10);
    }

    // Following, nothing is planned past the pulse after next: a pulse that comes late, or at a
    // new pace, can only have put that much in the wrong place. Once the pulses are late and
    // playback is to keep going without them, planning goes on at their last pace.
    _Use_decl_annotations_
    uint64_t PlaybackEngine::PlanUntil(uint64_t horizon) const noexcept
    {
        if (!m_following || m_followFreeRunning)
        {
            return horizon;
        }

        return std::min(horizon, m_followLastPulse + 2 * FollowedPulseInterval(m_segment.StartTick));
    }

    std::vector<TrackLaunchView> PlaybackEngine::LaunchState() const
    {
        std::scoped_lock guard{ m_lock };

        std::vector<TrackLaunchView> views{};

        auto const nowUnwrapped = m_playing && m_clock.Now ? Unwrap(TickAtTimestamp(m_clock.Now())) : m_segment.UnwrappedStart;

        for (auto const& [id, state] : m_launch)
        {
            if (state.Mode == TrackPlayMode::Timeline && !state.Pending)
            {
                continue;
            }

            TrackLaunchView view{};
            view.TrackId = id;
            view.Mode = state.Mode;
            view.ClipId = state.ClipId;
            view.Slot = state.Slot;
            view.Pending = state.Pending;
            view.PendingMode = state.PendingMode;
            view.PendingClipId = state.PendingClipId;
            view.PendingSlot = state.PendingSlot;
            view.PendingTick = Wrap(state.PendingAtUnwrapped);

            if (state.Mode == TrackPlayMode::Clip && m_sequence != nullptr && m_playing)
            {
                if (auto const clip = FindClip(*m_sequence, state.ClipId); clip != nullptr && clip->Length > 0)
                {
                    auto const into = nowUnwrapped - state.ClipStartUnwrapped;

                    if (into >= 0)
                    {
                        view.Progress = clip->Loop || into < clip->Length
                            ? static_cast<double>(into % clip->Length) / static_cast<double>(clip->Length)
                            : 1.0;
                        view.Pass = static_cast<uint64_t>(into / clip->Length);
                    }
                }
            }

            views.push_back(std::move(view));
        }

        return views;
    }

    void PlaybackEngine::StartThread()
    {
        if (m_threadRunning.exchange(true))
        {
            return;
        }

        m_thread = std::thread([this]() { ThreadMain(); });
    }

    void PlaybackEngine::StopThread() noexcept
    {
        if (!m_threadRunning.exchange(false))
        {
            return;
        }

        if (m_thread.joinable())
        {
            try
            {
                m_thread.join();
            }
            catch (...)
            {
                // Only possible if this were called from the engine's own thread, which it isn't.
            }
        }
    }

    void PlaybackEngine::ThreadMain() noexcept
    {
        // A high resolution timer wakes about half a millisecond late, where Sleep can be two.
        auto const timer = ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

        while (m_threadRunning.load())
        {
            try
            {
                Sweep();
            }
            catch (...)
            {
                // An exception must never leave this thread. The next sweep tries again.
            }

            uint32_t sweep{ 5000 };

            {
                std::scoped_lock guard{ m_lock };
                sweep = m_settings.SweepMicroseconds;
            }

            if (timer != nullptr)
            {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(sweep) * 10;
                ::SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0);
                ::WaitForSingleObject(timer, 100);
            }
            else
            {
                ::Sleep(std::max<DWORD>(1, sweep / 1000));
            }
        }

        if (timer != nullptr)
        {
            ::CloseHandle(timer);
        }
    }

    EngineCounters PlaybackEngine::Counters() const
    {
        std::scoped_lock guard{ m_lock };
        return m_counters;
    }
}
