// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "BeatDetectTests.h"

#include "BeatDetect.h"

#include <algorithm>
#include <cmath>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;
using midiapp::BeatFollow;
using midiapp::Onset;

namespace
{
    // At the sequence's 120 BPM, a second is 1920 ticks.
    constexpr double TicksPerSecond = 1920.0;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr uint16_t Loud = 52000;
    constexpr uint16_t Soft = 20000;

    double Weight(uint16_t velocity) noexcept
    {
        return static_cast<double>(velocity) / 65535.0;
    }

    struct Hit
    {
        double Seconds;
        uint16_t Velocity;
    };

    Clip PlayedClip(std::wstring id, std::vector<Hit> const& hits, int64_t clipTick)
    {
        Clip clip{};
        clip.Id = std::move(id);
        clip.Kind = ClipKind::Notes;
        clip.Loop = false;

        int64_t end{ 0 };

        for (auto const& hit : hits)
        {
            Note note{};
            note.Tick = std::llround(hit.Seconds * TicksPerSecond) - clipTick;
            note.Length = 240;
            note.Number = 60;
            note.Velocity = hit.Velocity;
            clip.Notes.push_back(note);
            end = std::max(end, note.Tick + note.Length);
        }

        clip.Length = (end / Bar + 1) * Bar;
        SortClip(clip);
        return clip;
    }

    // A 120 BPM song with track t playing the hits in clip c, placed at clipTick.
    Sequence Played(std::vector<Hit> const& hits, int64_t clipTick)
    {
        Sequence sequence{};
        sequence.Clips.push_back(PlayedClip(L"c", hits, clipTick));

        Track track{};
        track.Id = L"t";
        track.Timeline.push_back(Placement{ L"c", clipTick, 0 });
        sequence.Tracks.push_back(track);
        return sequence;
    }

    std::vector<Hit> Steady(double start, double interval, size_t count)
    {
        std::vector<Hit> hits{};

        for (size_t i = 0; i < count; ++i)
        {
            hits.push_back(Hit{ start + interval * static_cast<double>(i), Loud });
        }

        return hits;
    }

    // Where the part's notes are in the song after the edit, by song tick.
    std::vector<int64_t> NewSongTicks(Sequence const& sequence, BeatTempoEdit const& edit)
    {
        auto start = sequence.Tracks[0].Timeline[0].Tick;

        if (edit.Tracks.has_value())
        {
            start = (*edit.Tracks)[0].Timeline[0].Tick;
        }

        std::vector<int64_t> ticks{};

        for (auto const& note : edit.Clips.front().Notes)
        {
            ticks.push_back(start + note.Tick);
        }

        return ticks;
    }

    // Each beat played is on a beat of the song, from firstTick, and still sounds when it was played.
    // Beats inside a merged tempo change can be a hundredth of a beat off.
    void CheckOnTheBeats(Sequence const& sequence, BeatTempoEdit const& edit, std::vector<Hit> const& hits, int64_t firstTick)
    {
        auto const ticks = NewSongTicks(sequence, edit);
        TempoMap const updated{ edit.Tempo };

        VERIFY_ARE_EQUAL(hits.size(), ticks.size());

        for (size_t i = 0; i < ticks.size(); ++i)
        {
            auto const expected = firstTick + static_cast<int64_t>(i) * TicksPerQuarterNote;
            VERIFY_IS_TRUE(std::abs(ticks[i] - expected) <= TicksPerQuarterNote / 96, String().Format(L"beat %zu at %lld, expected %lld", i, ticks[i], expected));
            VERIFY_IS_TRUE(std::abs(updated.SecondsAtTick(ticks[i]) - hits[i].Seconds) < 0.002);
        }
    }
}

void BeatDetectTests::NotesPlayedTogetherAreOneOnset()
{
    // A chord rolled over 20 ms, then a note 100 ms later.
    auto const onsets = midiapp::FindOnsets({ { 1.0, Weight(Loud) }, { 1.01, Weight(Loud) }, { 1.02, Weight(Soft) }, { 1.12, Weight(Soft) } });

    VERIFY_ARE_EQUAL(size_t{ 2 }, onsets.size());
    VERIFY_ARE_EQUAL(1.0, onsets[0].Seconds);
    VERIFY_IS_TRUE(onsets[0].Weight > onsets[1].Weight * 2.0);
    VERIFY_ARE_EQUAL(1.12, onsets[1].Seconds);
}

void BeatDetectTests::ASteadyPartIsFoundNearTheGuess()
{
    // 100 BPM played, while the song says 120.
    std::vector<Onset> notes{};

    for (auto const& hit : Steady(0.3, 0.6, 24))
    {
        notes.push_back(Onset{ hit.Seconds, Weight(hit.Velocity) });
    }

    auto const onsets = midiapp::FindOnsets(notes);
    auto const period = midiapp::EstimateBeatPeriod(onsets, 0.5);
    VERIFY_IS_TRUE(std::abs(period - 0.6) < 0.01, String().Format(L"period %f", period));

    auto const beats = midiapp::TrackBeats(onsets, period, BeatFollow::Steady);
    VERIFY_ARE_EQUAL(size_t{ 24 }, beats.size());
    VERIFY_IS_TRUE(std::abs(beats.front() - 0.3) < 0.001);
    VERIFY_IS_TRUE(std::abs(beats.back() - (0.3 + 0.6 * 23)) < 0.02);
}

void BeatDetectTests::MissingBeatsAndOffBeatNotesDontLoseTheBeat()
{
    // 100 BPM a little unevenly, three beats not played, and soft notes between some beats.
    std::vector<Onset> notes{};

    for (int i = 0; i < 32; ++i)
    {
        auto const beat = 0.6 * i + (((i * 7) % 5) - 2) * 0.006;

        if (i != 5 && i != 6 && i != 17)
        {
            notes.push_back(Onset{ beat, Weight(Loud) });
        }

        if (i % 2 == 0 && i < 31)
        {
            notes.push_back(Onset{ 0.6 * i + 0.3, Weight(Soft) });
        }
    }

    auto const onsets = midiapp::FindOnsets(notes);
    auto const period = midiapp::EstimateBeatPeriod(onsets, 0.5);
    VERIFY_IS_TRUE(std::abs(period - 0.6) < 0.02, String().Format(L"period %f", period));

    auto const beats = midiapp::TrackBeats(onsets, period, BeatFollow::Some);
    VERIFY_ARE_EQUAL(size_t{ 32 }, beats.size());

    for (size_t i = 0; i < beats.size(); ++i)
    {
        VERIFY_IS_TRUE(std::abs(beats[i] - 0.6 * static_cast<double>(i)) < 0.03, String().Format(L"beat %zu at %f", i, beats[i]));
    }
}

void BeatDetectTests::BeatsGiveTempoChangesThatMergeAndStayUnderTheCap()
{
    std::vector<double> even{};

    for (int i = 0; i < 9; ++i)
    {
        even.push_back(0.6 * i);
    }

    auto const quarters = TempoPointsForBeats(even, 1920, BeatNoteTicks(BeatNote::Quarter));
    VERIFY_ARE_EQUAL(size_t{ 1 }, quarters.size());
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, quarters[0].Tick);
    VERIFY_IS_TRUE(std::abs(quarters[0].BeatsPerMinute - 100.0) < 0.001);

    // The same playing felt as eighth notes is half the tempo in quarter notes.
    auto const eighths = TempoPointsForBeats(even, 0, BeatNoteTicks(BeatNote::Eighth));
    VERIFY_IS_TRUE(std::abs(eighths[0].BeatsPerMinute - 50.0) < 0.001);

    // Uneven beats need a change on every beat, unless there's a cap.
    std::vector<double> uneven{ 0.0 };

    for (int i = 1; i < 21; ++i)
    {
        uneven.push_back(uneven.back() + (i % 2 == 0 ? 0.55 : 0.65));
    }

    auto const every = TempoPointsForBeats(uneven, 0, TicksPerQuarterNote);
    VERIFY_ARE_EQUAL(size_t{ 20 }, every.size());
    VERIFY_ARE_EQUAL(TicksPerQuarterNote * 19, every.back().Tick);

    auto const capped = TempoPointsForBeats(uneven, 0, TicksPerQuarterNote, 3);
    VERIFY_IS_TRUE(capped.size() <= 3);
    VERIFY_IS_TRUE(std::abs(capped[0].BeatsPerMinute - 100.0) < 1.0);
}

void BeatDetectTests::ASteadyPartLandsOnTheBeatsAndKeepsItsTime()
{
    // Placed at bar 2 (2 seconds), first beat 0.2 seconds in, 100 BPM against the song's 120.
    auto const hits = Steady(2.2, 0.6, 24);
    auto const sequence = Played(hits, Bar);

    BeatTempoSettings settings{};
    settings.StartBeatsPerMinute = 120.0;

    auto const edit = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, settings);

    VERIFY_ARE_EQUAL(static_cast<int>(BeatTempoProblem::None), static_cast<int>(edit.Problem));
    VERIFY_ARE_EQUAL(size_t{ 24 }, edit.Beats);
    VERIFY_IS_TRUE(std::abs(edit.SlowestBeatsPerMinute - 100.0) < 0.5);
    VERIFY_IS_TRUE(std::abs(edit.FastestBeatsPerMinute - 100.0) < 0.5);

    // Before the lead-in nothing changes, and the first beat is on bar 2.
    VERIFY_ARE_EQUAL(int64_t{ 0 }, edit.Tempo.front().Tick);
    VERIFY_ARE_EQUAL(120.0, edit.Tempo.front().BeatsPerMinute);
    CheckOnTheBeats(sequence, edit, hits, Bar);
}

void BeatDetectTests::AnAcceleratingPartLandsOnTheBeats()
{
    // From 90 to 130 BPM over 40 beats, from the very start of the song.
    std::vector<Hit> hits{ { 0.0, Loud } };

    for (int i = 1; i < 40; ++i)
    {
        hits.push_back(Hit{ hits.back().Seconds + 60.0 / (90.0 + 40.0 * i / 39.0), Loud });
    }

    auto const sequence = Played(hits, 0);

    BeatTempoSettings settings{};
    settings.StartBeatsPerMinute = 100.0;
    settings.Drift = BeatFollow::Free;

    auto const edit = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, settings);

    VERIFY_ARE_EQUAL(static_cast<int>(BeatTempoProblem::None), static_cast<int>(edit.Problem));
    VERIFY_ARE_EQUAL(size_t{ 40 }, edit.Beats);
    VERIFY_IS_TRUE(edit.SlowestBeatsPerMinute < 95.0);
    VERIFY_IS_TRUE(edit.FastestBeatsPerMinute > 125.0);
    VERIFY_IS_TRUE(edit.TempoChanges > 10);
    CheckOnTheBeats(sequence, edit, hits, 0);
}

void BeatDetectTests::OtherTracksKeepTheirBeatsOrTheirTime()
{
    auto const hits = Steady(2.2, 0.6, 24);
    auto sequence = Played(hits, Bar);

    // Another track's clip at 5 seconds, with a note half a second in, and a tempo change well
    // after the part.
    sequence.Clips.push_back(PlayedClip(L"d", { { 5.5, Loud } }, 9600));

    Track other{};
    other.Id = L"o";
    other.Timeline.push_back(Placement{ L"d", 9600, 0 });
    sequence.Tracks.push_back(other);
    sequence.Tempo.push_back(TempoPoint{ Bar * 10, 140.0, false });

    BeatTempoSettings settings{};

    auto const onBeats = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, settings);
    VERIFY_IS_TRUE(onBeats.Tracks.has_value());
    VERIFY_ARE_EQUAL(int64_t{ 9600 }, (*onBeats.Tracks)[1].Timeline[0].Tick);
    VERIFY_ARE_EQUAL(size_t{ 1 }, onBeats.Clips.size());
    VERIFY_ARE_EQUAL(Bar * 10, onBeats.Tempo.back().Tick);
    VERIFY_ARE_EQUAL(140.0, onBeats.Tempo.back().BeatsPerMinute);

    settings.KeepOthersInRealTime = true;

    auto const inTime = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, settings);
    TempoMap const updated{ inTime.Tempo };
    auto const& placement = (*inTime.Tracks)[1].Timeline[0];

    VERIFY_IS_TRUE(std::abs(updated.SecondsAtTick(placement.Tick) - 5.0) < 0.002);
    VERIFY_ARE_EQUAL(size_t{ 2 }, inTime.Clips.size());
    VERIFY_IS_TRUE(std::abs(updated.SecondsAtTick(placement.Tick + inTime.Clips[1].Notes[0].Tick) - 5.5) < 0.002);

    // The part's last beat was at tick 30720 and is now at 25920, so the later change moves as much.
    VERIFY_IS_TRUE(std::abs(inTime.Tempo.back().Tick - (Bar * 10 - 4800)) <= 1);
    VERIFY_ARE_EQUAL(140.0, inTime.Tempo.back().BeatsPerMinute);
    CheckOnTheBeats(sequence, inTime, hits, Bar);
}

void BeatDetectTests::SharedAndLoopingClipsAreRefused()
{
    auto sequence = Played(Steady(0.0, 0.6, 16), 0);
    sequence.Tracks[0].Timeline.push_back(Placement{ L"c", Bar * 20, 0 });

    auto edit = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, {});
    VERIFY_ARE_EQUAL(static_cast<int>(BeatTempoProblem::Shared), static_cast<int>(edit.Problem));

    sequence.Tracks[0].Timeline.pop_back();
    sequence.Clips[0].Loop = true;
    sequence.Tracks[0].Timeline[0].Length = sequence.Clips[0].Length * 2;

    edit = PlanBeatTempo(sequence, L"t", sequence.Tracks[0].Timeline[0], {}, {});
    VERIFY_ARE_EQUAL(static_cast<int>(BeatTempoProblem::Loops), static_cast<int>(edit.Problem));
}
