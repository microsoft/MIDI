// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HeardRecordTests.h"
#include "CountedAllocations.h"
#include "SequenceTestData.h"

#include "HeardRecord.h"
#include "PerformanceEffects.h"
#include "PlaybackEngine.h"
#include "SequenceGenerator.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // The fake clock counts microseconds: at 120 BPM a quarter note is 500,000, and the music
    // starts 20,000 after Play.
    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    // The engine works times out from the tempo map, which can round a microsecond differently.
    bool Near(uint64_t a, uint64_t b) noexcept
    {
        return (a > b ? a - b : b - a) <= 2;
    }

    struct Sent
    {
        uint64_t Timestamp{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    class Recorder final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept override
        {
            try
            {
                Sent message{ timestamp, {} };
                std::copy_n(words, std::min<uint8_t>(wordCount, 4), message.Words.begin());

                std::scoped_lock guard{ m_lock };
                m_sent.push_back(message);
            }
            catch (...)
            {
            }
        }

        std::vector<Sent> All()
        {
            std::scoped_lock guard{ m_lock };
            return m_sent;
        }

    private:
        std::mutex m_lock{};
        std::vector<Sent> m_sent{};
    };

    struct Fixture
    {
        uint64_t Now{ PlayPressedAt };
        Recorder Output{};
        PlaybackEngine Engine{ Output, EngineClock{ [this]() { return Now; }, 1000000 } };
    };

    void RunUntil(Fixture& f, uint64_t end)
    {
        for (; f.Now < end; f.Now += 5000)
        {
            f.Engine.Sweep();
        }
    }

    std::shared_ptr<Sequence const> Snapshot(Sequence const& sequence)
    {
        return std::make_shared<Sequence const>(sequence);
    }

    // A bar of eighth notes on one number, looping.
    Clip Eighths(std::wstring const& id, uint8_t number)
    {
        Clip clip{};
        clip.Id = id;
        clip.Name = id;
        clip.Length = Bar;
        clip.Loop = true;

        for (int64_t tick = 0; tick < Bar; tick += Beat / 2)
        {
            clip.Notes.push_back(testdata::MakeNote(tick, Beat / 4, number));
        }

        return clip;
    }

    Track KeysTrack(std::wstring const& id, std::wstring const& clipId)
    {
        Track track{};
        track.Id = id;
        track.Name = id;
        track.Transpose = true;
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline = { Placement{ clipId, 0, Bar * 8 } };
        return track;
    }

    // Track t-1 plays c-a (note 60) on its timeline. c-b (note 72) is there to launch.
    Sequence TwoClips()
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Clips = { Eighths(L"c-a", 60), Eighths(L"c-b", 72) };
        sequence.Tracks = { KeysTrack(L"t-1", L"c-a") };
        NormalizeSequence(sequence);
        return sequence;
    }

    // The stretch heard on a track at a time, which has to be there.
    HeardStretch Heard(Fixture const& f, std::wstring const& trackId, uint64_t timestamp)
    {
        auto const lookup = f.Engine.HeardAt(trackId, timestamp);

        if (lookup.Result != HeardResult::Found)
        {
            Log::Comment(String().Format(L"%s at %llu: result %d", trackId.c_str(), timestamp, static_cast<int32_t>(lookup.Result)));
        }

        VERIFY_IS_TRUE(lookup.Result == HeardResult::Found);
        return lookup.Stretch;
    }

    // A piece of rendering for the ring on its own: k-th in a row, each starting where the last
    // ended, 100 clock units and 10 ticks long.
    HeardStretch Piece(uint64_t k, uint32_t run, int32_t shift)
    {
        HeardStretch piece{};
        piece.From = 1000 + k * 100;
        piece.To = piece.From + 100;
        piece.StartTick = static_cast<int64_t>(k) * 10;
        piece.EndTick = piece.StartTick + 10;
        piece.StartUnwrapped = piece.StartTick;
        piece.Run = run;
        piece.Harmony.Shift = shift;
        return piece;
    }

    bool IsNoteOn(Sent const& message, uint8_t number) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == 0x9 && ((message.Words[0] >> 8) & 0x7F) == number;
    }
}

void HeardRecordTests::ALaunchIsHeardWhenItPlaysNotWhenItsRendered()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));
    f.Engine.LaunchClip(L"t-1", L"c-b", Bar);

    // 10 ms before the bar, playback has rendered past it and switched to c-b, but what's heard
    // is still the timeline, up to the bar.
    RunUntil(f, At(Bar) - 10000);
    auto const timeline = Heard(f, L"t-1", f.Now);
    VERIFY_IS_TRUE(timeline.Play == HeardPlay::Timeline);
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, timeline.Clip);
    VERIFY_ARE_EQUAL(Bar, timeline.EndTick);
    VERIFY_IS_TRUE(Near(At(Bar), timeline.To));

    auto const launched = Heard(f, L"t-1", At(Bar) + 1000);
    VERIFY_IS_TRUE(launched.Play == HeardPlay::LaunchedClip);
    VERIFY_ARE_EQUAL(HeardClipHash(L"c-b"), launched.Clip);
    VERIFY_ARE_EQUAL(Bar, launched.ClipStartUnwrapped);
    VERIFY_ARE_EQUAL(Bar, launched.StartTick);
    VERIFY_IS_TRUE(Near(At(Bar), launched.From));
}

void HeardRecordTests::TheLauncherShowsALaunchOnceItsHeard()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));
    f.Engine.LaunchClip(L"t-1", L"c-b", Bar, 1);

    // Playback has rendered past the bar and switched to c-b, but the bar isn't heard yet: the
    // launcher still shows the timeline, with c-b waiting.
    RunUntil(f, At(Bar) - 10000);
    auto views = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, views.size());
    VERIFY_IS_TRUE(views[0].Mode == TrackPlayMode::Timeline);
    VERIFY_IS_TRUE(views[0].Queues(L"c-b", 1));
    VERIFY_IS_FALSE(views[0].Plays(L"c-b", 1));
    VERIFY_ARE_EQUAL(Bar, views[0].PendingTick);

    // What's rendered has switched already.
    VERIFY_IS_TRUE(views[0].Rendered.Plays(L"c-b", 1));
    VERIFY_IS_FALSE(views[0].Rendered.Pending);

    RunUntil(f, At(Bar) + 10000);
    views = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, views.size());
    VERIFY_IS_TRUE(views[0].Plays(L"c-b", 1));
    VERIFY_IS_FALSE(views[0].Pending);
    VERIFY_IS_TRUE(views[0].Rendered.Plays(L"c-b", 1));
}

void HeardRecordTests::ALaunchedClipsProgressAndPassFollowWhatsHeard()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));
    f.Engine.LaunchClip(L"t-1", L"c-b", Bar);

    // c-b is a bar long, launched at bar 1: a beat into its second time round.
    RunUntil(f, At(Bar * 2 + Beat));
    auto views = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, views.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"c-b" }, views[0].ClipId);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, views[0].Pass);
    VERIFY_IS_TRUE(std::abs(views[0].Progress - 0.25) < 0.01);

    // c-a takes over at bar 3. Rendered, not heard: c-b is still near the end of that pass.
    f.Engine.LaunchClip(L"t-1", L"c-a", Bar);
    RunUntil(f, At(Bar * 3) - 10000);
    views = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, views.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"c-b" }, views[0].ClipId);
    VERIFY_ARE_EQUAL(std::wstring{ L"c-a" }, views[0].PendingClipId);
    VERIFY_ARE_EQUAL(std::wstring{ L"c-a" }, views[0].Rendered.ClipId);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, views[0].Pass);
    VERIFY_IS_TRUE(views[0].Progress > 0.99);

    // Heard, c-a starts its first pass.
    RunUntil(f, At(Bar * 3 + Beat));
    views = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, views.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"c-a" }, views[0].ClipId);
    VERIFY_IS_FALSE(views[0].Pending);
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, views[0].Pass);
    VERIFY_IS_TRUE(std::abs(views[0].Progress - 0.25) < 0.01);
}

void HeardRecordTests::GoingRoundTheLoopKeepsCountingALaunchedClipsPasses()
{
    auto sequence = TwoClips();
    sequence.Tracks.push_back(KeysTrack(L"t-2", L"c-a"));
    NormalizeSequence(sequence);

    Fixture f{};
    f.Engine.SetSequence(Snapshot(sequence));

    EngineSettings settings{};
    settings.LoopEnabled = true;
    settings.LoopStart = 0;
    settings.LoopEnd = Bar * 2;
    f.Engine.SetSettings(settings);

    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));
    f.Engine.LaunchClip(L"t-1", L"c-b", Bar);

    // Three and a half bars in is a bar and a half into the loop's second time round.
    RunUntil(f, At(Bar * 3 + Bar / 2));
    constexpr auto heardTick = Bar + Bar / 2;

    auto const launched = Heard(f, L"t-1", f.Now);
    VERIFY_IS_TRUE(launched.Play == HeardPlay::LaunchedClip);
    VERIFY_ARE_EQUAL(Bar, launched.ClipStartUnwrapped);
    VERIFY_IS_TRUE(launched.StartTick <= heardTick && heardTick < launched.EndTick);
    VERIFY_IS_TRUE(launched.EndTick <= Bar * 2);
    VERIFY_ARE_EQUAL(Bar * 2, launched.StartUnwrapped - launched.StartTick);

    // Launched at bar 1, it's on its third time through (pass 2).
    auto const heardUnwrapped = launched.StartUnwrapped + (heardTick - launched.StartTick);
    VERIFY_ARE_EQUAL(int64_t{ 2 }, (heardUnwrapped - launched.ClipStartUnwrapped) / Bar);

    // The timeline's stretch is in song ticks, round the loop.
    auto const timeline = Heard(f, L"t-2", f.Now);
    VERIFY_IS_TRUE(timeline.Play == HeardPlay::Timeline);
    VERIFY_IS_TRUE(timeline.StartTick <= heardTick && heardTick < timeline.EndTick);
    VERIFY_IS_TRUE(timeline.From + 2 >= At(Bar * 2));
}

void HeardRecordTests::ATransposeStartsANewStretchWhereItsFirstHeard()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2) + 5000);

    // From the transpose keyboard, while the note at beat 2 has already been handed over.
    f.Engine.SetTransposeAmount(f.Now, 5, true);
    RunUntil(f, At(Bar + Beat));

    auto const sent = f.Output.All();
    auto const moved = std::find_if(sent.begin(), sent.end(), [](Sent const& message) { return IsNoteOn(message, 65); });
    VERIFY_IS_TRUE(moved != sent.end());

    auto const plain = std::find_if(std::make_reverse_iterator(moved), sent.rend(), [](Sent const& message) { return IsNoteOn(message, 60); });
    VERIFY_IS_TRUE(plain != sent.rend());

    auto const before = Heard(f, L"t-1", plain->Timestamp);
    auto const after = Heard(f, L"t-1", moved->Timestamp);
    VERIFY_ARE_EQUAL(int32_t{ 0 }, before.Harmony.Shift);
    VERIFY_ARE_EQUAL(int32_t{ 5 }, after.Harmony.Shift);
    VERIFY_IS_TRUE(after.Transposes);

    // The stretch with the new amount starts after the last note heard without it and by the
    // first heard with it, where the one before ends.
    VERIFY_IS_TRUE(after.From > plain->Timestamp && after.From <= moved->Timestamp);
    VERIFY_ARE_EQUAL(before.To, after.From);
    VERIFY_ARE_EQUAL(before.EndTick, after.StartTick);
}

void HeardRecordTests::FillStartsOnItsGrid()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat) + 7000);

    auto const pressedAt = f.Now;
    auto const pressedTick = f.Engine.TickAtTime(pressedAt);
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::None, true });
    RunUntil(f, At(Bar));

    auto const fill = Heard(f, L"t-1", f.Now);
    VERIFY_IS_TRUE(fill.Fill);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, fill.StartTick % EffectChangeGrid);
    VERIFY_IS_TRUE(fill.StartTick >= pressedTick);
    VERIFY_IS_TRUE(fill.From >= pressedAt);

    auto const before = Heard(f, L"t-1", fill.From - 1);
    VERIFY_IS_FALSE(before.Fill);
    VERIFY_ARE_EQUAL(fill.StartTick, before.EndTick);
}

void HeardRecordTests::AFrozenPassIsRecordedUntilItsThawed()
{
    auto generator = MakeChanceMelodyGenerator();
    generator.ChangesEachPass = true;

    Clip clip{};
    clip.Id = L"c-g";
    clip.Kind = ClipKind::Generator;
    clip.Name = L"Melody";
    clip.Seed = 4321;
    clip.Length = Bar;
    clip.Loop = true;
    clip.Generator = std::move(generator);

    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
    sequence.Clips = { clip };
    sequence.Tracks = { KeysTrack(L"t-1", L"c-g") };
    NormalizeSequence(sequence);

    Fixture f{};
    f.Engine.SetSequence(Snapshot(sequence));
    f.Engine.Play(0);
    RunUntil(f, At(Bar + Bar / 2));
    f.Engine.SetGeneratorFrozen(L"c-g", true);
    RunUntil(f, At(Bar * 2 + Bar / 2));

    constexpr auto hash = HeardClipHash(L"c-g");

    // Frozen half way through its second pass (pass 1), it plays pass 1 in the third bar.
    auto const frozen = Heard(f, L"t-1", f.Now);
    VERIFY_IS_TRUE(frozen.Pins.PassOf(hash).has_value());
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, *frozen.Pins.PassOf(hash));
    VERIFY_IS_FALSE(frozen.Pins.More);

    f.Engine.SetGeneratorFrozen(L"c-g", false);
    RunUntil(f, At(Bar * 3 + Bar / 2));

    auto const thawed = Heard(f, L"t-1", f.Now);
    VERIFY_IS_FALSE(thawed.Pins.PassOf(hash).has_value());
    VERIFY_ARE_EQUAL(0, static_cast<int32_t>(thawed.Pins.Count));

    auto const before = Heard(f, L"t-1", At(Bar / 2));
    VERIFY_ARE_EQUAL(0, static_cast<int32_t>(before.Pins.Count));
}

void HeardRecordTests::ARingTooSmallSaysUnavailableNeverAWrongStretch()
{
    constexpr uint64_t written = HeardStretchesPerTrack + 8;

    HeardRing ring{};

    for (uint64_t k = 0; k < written; ++k)
    {
        ring.Write(Piece(k, 1, static_cast<int32_t>(k)));
    }

    // The first eight were written over.
    for (uint64_t k = 0; k < 8; ++k)
    {
        VERIFY_IS_TRUE(ring.Find(Piece(k, 1, 0).From + 50, 1).Result == HeardResult::Unavailable);
    }

    for (uint64_t k = 8; k < written; ++k)
    {
        auto const found = ring.Find(Piece(k, 1, 0).From + 50, 1);
        VERIFY_IS_TRUE(found.Result == HeardResult::Found);
        VERIFY_ARE_EQUAL(static_cast<int32_t>(k), found.Stretch.Harmony.Shift);
        VERIFY_ARE_EQUAL(k, found.Stretch.Sequence);
    }

    // Past the newest isn't heard yet.
    VERIFY_IS_TRUE(ring.Find(Piece(written, 1, 0).From, 1).Result == HeardResult::NotYet);

    // A new run's first stretch: before it is not heard yet in that run, and never the older
    // run's stretch at that time.
    ring.Write(Piece(written + 5, 2, 0));
    VERIFY_IS_TRUE(ring.Find(Piece(20, 1, 0).From + 50, 2).Result == HeardResult::NotYet);

    auto const second = ring.Find(Piece(written + 5, 2, 0).From, 2);
    VERIFY_IS_TRUE(second.Result == HeardResult::Found);
    VERIFY_ARE_EQUAL(uint32_t{ 2 }, second.Stretch.Run);
    VERIFY_ARE_EQUAL(uint32_t{ 0 }, second.Stretch.RunIndex);
}

void HeardRecordTests::AJumpNeverUsesAnOlderRun()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Bar));

    HeardWatch watch{};
    auto const first = f.Engine.HeardAt(L"t-1", f.Now);
    VERIFY_IS_TRUE(first.Result == HeardResult::Found);
    VERIFY_IS_NOT_NULL(watch.Update(first));

    // Back to the start while playing. Tick 0 was heard in the older run too.
    f.Engine.Play(0);
    auto const jumpedAt = f.Now;

    auto const gap = f.Engine.HeardAt(L"t-1", jumpedAt);
    VERIFY_IS_TRUE(gap.Result == HeardResult::NotYet);
    VERIFY_IS_TRUE(gap.Run > first.Run);
    VERIFY_IS_NULL(watch.Update(gap));
    VERIFY_IS_FALSE(f.Engine.HeardAt(L"t-1", At(Beat)).Result == HeardResult::Found);

    RunUntil(f, jumpedAt + 100000);
    auto const again = Heard(f, L"t-1", f.Now);
    VERIFY_ARE_EQUAL(gap.Run, again.Run);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, again.StartTick);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, again.StartUnwrapped);
    VERIFY_IS_TRUE(again.From > jumpedAt);
}

void HeardRecordTests::StopForgetsWhatWasHeard()
{
    Fixture f{};
    f.Engine.SetSequence(Snapshot(TwoClips()));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));

    HeardWatch watch{};
    auto const playing = f.Engine.HeardAt(L"t-1", f.Now);
    VERIFY_IS_TRUE(playing.Result == HeardResult::Found);
    VERIFY_IS_NOT_NULL(watch.Update(playing));

    f.Engine.Stop();

    auto const stopped = f.Engine.HeardAt(L"t-1", f.Now);
    VERIFY_IS_TRUE(stopped.Result == HeardResult::NotYet);
    VERIFY_IS_TRUE(stopped.Run > playing.Run);
    VERIFY_IS_NULL(watch.Update(stopped));

    f.Engine.Play(0);
    RunUntil(f, f.Now + 100000);
    auto const again = Heard(f, L"t-1", f.Now);
    VERIFY_IS_TRUE(again.Run > stopped.Run);
}

void HeardRecordTests::ASongHandedOverWhilePlayingKeepsTheRecord()
{
    Fixture f{};
    auto const sequence = TwoClips();
    f.Engine.SetSequence(Snapshot(sequence));
    f.Engine.Play(0);
    RunUntil(f, At(Beat * 2));

    auto const before = Heard(f, L"t-1", At(Beat));

    // An edit with the same tracks.
    auto edited = sequence;
    edited.Clips[0].Notes[0].Number = 62;
    f.Engine.SetSequence(Snapshot(edited));
    VERIFY_ARE_EQUAL(before.From, Heard(f, L"t-1", At(Beat)).From);

    // A track added: t-1 keeps its record, and the new track has its own.
    auto added = edited;
    added.Tracks.push_back(KeysTrack(L"t-2", L"c-b"));
    NormalizeSequence(added);
    f.Engine.SetSequence(Snapshot(added));
    RunUntil(f, At(Beat * 3));

    auto const kept = Heard(f, L"t-1", At(Beat));
    VERIFY_ARE_EQUAL(before.From, kept.From);
    VERIFY_ARE_EQUAL(before.Run, kept.Run);
    VERIFY_IS_TRUE(Heard(f, L"t-2", f.Now).Play == HeardPlay::Timeline);

    // A track taken away has nothing more to say.
    f.Engine.SetSequence(Snapshot(edited));
    VERIFY_IS_TRUE(f.Engine.HeardAt(L"t-2", f.Now).Result == HeardResult::NotYet);
    VERIFY_ARE_EQUAL(before.From, Heard(f, L"t-1", At(Beat)).From);
}

void HeardRecordTests::AReaderRacingTheWriterNeverGetsATornCopy()
{
    // Each context covers two pieces, so the writer both starts stretches and makes them longer.
    // Every field of a stretch follows from its context number, so a copy mixing two writes shows.
    auto const piece = [](uint64_t k)
    {
        auto const c = k / 2;

        HeardStretch stretch{};
        stretch.From = 1000 + k * 100;
        stretch.To = stretch.From + 100;
        stretch.StartTick = static_cast<int64_t>(k) * 10;
        stretch.EndTick = stretch.StartTick + 10;
        stretch.StartUnwrapped = stretch.StartTick + 7;
        stretch.Run = 1;
        stretch.Play = c % 2 == 0 ? HeardPlay::Timeline : HeardPlay::LaunchedClip;
        stretch.Clip = c * 31 + 3;
        stretch.ClipStartUnwrapped = static_cast<int64_t>(c) * 5;
        stretch.Harmony.Shift = static_cast<int32_t>(c % 1000);
        stretch.Harmony.Chord = KeyboardChord{ static_cast<uint8_t>(c % 12), std::nullopt, std::nullopt };
        stretch.Fill = c % 5 == 0;
        stretch.Pins.Add(c, c + 1);
        return stretch;
    };

    auto const consistent = [](HeardStretch const& stretch)
    {
        auto const c = stretch.Sequence;
        return stretch.From == 1000 + c * 200 && (stretch.To == stretch.From + 100 || stretch.To == stretch.From + 200) &&
            stretch.StartTick == static_cast<int64_t>(c) * 20 && stretch.EndTick == stretch.StartTick + static_cast<int64_t>(stretch.To - stretch.From) / 10 &&
            stretch.StartUnwrapped == stretch.StartTick + 7 && stretch.Run == 1 &&
            stretch.Play == (c % 2 == 0 ? HeardPlay::Timeline : HeardPlay::LaunchedClip) && stretch.Clip == c * 31 + 3 &&
            stretch.ClipStartUnwrapped == static_cast<int64_t>(c) * 5 && stretch.Harmony.Shift == static_cast<int32_t>(c % 1000) &&
            stretch.Harmony.Chord.has_value() && stretch.Harmony.Chord->Root == c % 12 && stretch.Fill == (c % 5 == 0) &&
            stretch.Pins.Count == 1 && stretch.Pins.Pins[0] == HeardPin{ c, c + 1 };
    };

    HeardRing ring{};
    std::atomic<bool> stop{ false };
    std::atomic<uint64_t> latest{ 0 };

    std::thread writer{ [&]()
    {
        for (uint64_t k = 0; !stop.load(std::memory_order_relaxed); ++k)
        {
            ring.Write(piece(k));
            latest.store(k, std::memory_order_release);

            // Slow enough that the reader finds stretches still in the ring, fast enough to race it.
            for (uint64_t spin = 0; spin < (k % 8) * 64 && !stop.load(std::memory_order_relaxed); ++spin)
            {
            }
        }
    } };

    struct Joiner
    {
        std::atomic<bool>& Stop;
        std::thread& Thread;

        ~Joiner()
        {
            Stop.store(true);
            Thread.join();
        }
    } joiner{ stop, writer };

    while (latest.load(std::memory_order_acquire) < HeardStretchesPerTrack * 4)
    {
        std::this_thread::yield();
    }

    HeardWatch watch{};
    std::optional<uint64_t> lastFound{};
    size_t found{ 0 };
    size_t lost{ 0 };
    size_t unavailable{ 0 };
    size_t torn{ 0 };
    size_t keptWrong{ 0 };
    size_t other{ 0 };

    auto const until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);

    for (uint64_t i = 0; std::chrono::steady_clock::now() < until; ++i)
    {
        // Somewhere in the newest stretches, or a little too far back.
        auto const k = latest.load(std::memory_order_acquire) - (i % 80);
        auto const timestamp = 1000 + k * 100 + 50;
        auto const lookup = ring.Find(timestamp, 1);
        auto const* const shown = watch.Update(lookup);

        switch (lookup.Result)
        {
        case HeardResult::Found:
            ++found;
            lastFound = lookup.Stretch.From;

            if (!consistent(lookup.Stretch) || timestamp < lookup.Stretch.From || timestamp >= lookup.Stretch.To)
            {
                ++torn;
            }
            break;
        case HeardResult::LostRace:
            ++lost;

            // The loser shows what it found last.
            if (lastFound.has_value() && (shown == nullptr || shown->From != *lastFound))
            {
                ++keptWrong;
            }
            break;
        case HeardResult::Unavailable:
            ++unavailable;
            lastFound.reset();
            break;
        default:
            ++other;
            break;
        }
    }

    Log::Comment(String().Format(L"found %zu, lost race %zu, unavailable %zu, other %zu", found, lost, unavailable, other));

    VERIFY_ARE_EQUAL(size_t{ 0 }, torn);
    VERIFY_ARE_EQUAL(size_t{ 0 }, keptWrong);
    VERIFY_ARE_EQUAL(size_t{ 0 }, other);
    VERIFY_IS_TRUE(found > 0);
}

void HeardRecordTests::WritingNeverAllocates()
{
    // The counter counts.
    size_t counted{ 0 };

    {
        testalloc::CountedAllocations allocations{};
        auto const one = std::make_unique<int>(1);
        counted = allocations.Count();
    }

    VERIFY_ARE_EQUAL(size_t{ 1 }, counted);

    // Writing stretches, new ones and longer ones, round the ring more than once, and reading
    // them back.
    HeardRing ring{};
    size_t found{ 0 };

    {
        testalloc::CountedAllocations allocations{};

        for (uint64_t k = 0; k < HeardStretchesPerTrack * 3; ++k)
        {
            ring.Write(Piece(k, 1, static_cast<int32_t>(k / 3)));
        }

        for (uint64_t k = HeardStretchesPerTrack * 2; k < HeardStretchesPerTrack * 3; ++k)
        {
            found += ring.Find(Piece(k, 1, 0).From, 1).Result == HeardResult::Found ? 1 : 0;
        }

        counted = allocations.Count();
    }

    VERIFY_ARE_EQUAL(size_t{ 0 }, counted);
    VERIFY_ARE_EQUAL(static_cast<size_t>(HeardStretchesPerTrack), found);
}
