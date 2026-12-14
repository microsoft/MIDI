// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "BeatDetect.h"
#include "LyricStreams.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

namespace midisequencer
{
    namespace
    {
        double Clamped(double beatsPerMinute) noexcept
        {
            return std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
        }

        // The tick nearest a time.
        int64_t NearestTick(TempoMap const& map, double seconds) noexcept
        {
            if (!(seconds > 0.0))
            {
                return 0;
            }

            auto const below = map.TickAtSeconds(seconds);
            auto const tick = std::abs(map.SecondsAtTick(below + 1) - seconds) < std::abs(map.SecondsAtTick(below) - seconds) ? below + 1 : below;
            return std::clamp<int64_t>(tick, 0, SequenceLimits{}.MaximumTick);
        }

        // Where a song tick goes when the tempo map changes and it keeps sounding at the same time,
        // plus a shift in seconds.
        struct Retimer
        {
            TempoMap const& Old;
            TempoMap const& New;

            int64_t operator()(int64_t tick, double shift = 0.0) const noexcept
            {
                return NearestTick(New, Old.SecondsAtTick(tick) + shift);
            }
        };

        int64_t PlayedLength(Clip const& clip, Placement const& placement) noexcept
        {
            return placement.Length > 0 ? placement.Length : clip.Length;
        }

        bool Loops(Clip const& clip, Placement const& placement) noexcept
        {
            return clip.Loop && placement.Length > clip.Length;
        }

        // A clip's notes, events and lanes, and its length, moved to keep their time, for a clip
        // placed at clipStart. Returns the clip's new start.
        int64_t RetimeClip(Clip& clip, int64_t clipStart, Retimer const& retime, double shift)
        {
            auto const start = retime(clipStart, shift);

            for (auto& note : clip.Notes)
            {
                auto const from = retime(clipStart + note.Tick, shift);
                auto const to = retime(clipStart + note.Tick + note.Length, shift);
                note.Tick = from - start;
                note.Length = std::max<int64_t>(1, to - from);
            }

            for (auto& event : clip.Events)
            {
                event.Tick = retime(clipStart + event.Tick, shift) - start;
            }

            for (auto& lane : clip.Lanes)
            {
                for (auto& point : lane.Points)
                {
                    point.Tick = retime(clipStart + point.Tick, shift) - start;
                }
            }

            clip.Length = std::max<int64_t>(1, retime(clipStart + clip.Length, shift) - start);
            SortClip(clip);
            return start;
        }

        void RetimePlacement(Placement& placement, int64_t newStart, Retimer const& retime, double shift) noexcept
        {
            if (placement.Length > 0)
            {
                placement.Length = std::max<int64_t>(1, retime(placement.Tick + placement.Length, shift) - newStart);
            }

            placement.Tick = newStart;
        }
    }

    _Use_decl_annotations_
    int64_t BeatNoteTicks(BeatNote beat) noexcept
    {
        switch (beat)
        {
        case BeatNote::Eighth: return TicksPerQuarterNote / 2;
        case BeatNote::Half: return TicksPerQuarterNote * 2;
        default: return TicksPerQuarterNote;
        }
    }

    _Use_decl_annotations_
    std::vector<TempoPoint> TempoPointsForBeats(std::vector<double> const& beats, int64_t firstTick, int64_t beatTicks, size_t maximumPoints)
    {
        std::vector<TempoPoint> points{};

        if (beatTicks <= 0)
        {
            return points;
        }

        auto const quarters = static_cast<double>(beatTicks) / static_cast<double>(TicksPerQuarterNote);

        for (auto const& tempo : midiapp::TemposForBeats(beats, quarters, MinimumBeatsPerMinute, MaximumBeatsPerMinute, maximumPoints))
        {
            TempoPoint point{};
            point.Tick = firstTick + static_cast<int64_t>(tempo.FirstBeat) * beatTicks;
            point.BeatsPerMinute = tempo.BeatsPerMinute;
            points.push_back(point);
        }

        return points;
    }


    _Use_decl_annotations_
    BeatTempoEdit PlanBeatTempo(
        Sequence const& sequence,
        std::wstring_view trackId,
        Placement const& placement,
        std::vector<Note> const& notes,
        BeatTempoSettings const& settings)
    {
        BeatTempoEdit edit{};
        auto const clip = FindClip(sequence, placement.ClipId);

        if (clip == nullptr || clip->Kind != ClipKind::Notes)
        {
            edit.Problem = BeatTempoProblem::NotNotes;
            return edit;
        }

        if (CountClipUses(sequence, clip->Id) > 1)
        {
            edit.Problem = BeatTempoProblem::Shared;
            return edit;
        }

        if (Loops(*clip, placement))
        {
            edit.Problem = BeatTempoProblem::Loops;
            return edit;
        }

        TempoMap const old{ sequence.Tempo };
        auto const clipStart = placement.Tick;
        auto const& source = notes.empty() ? clip->Notes : notes;

        std::vector<midiapp::Onset> hits{};
        hits.reserve(std::min(source.size(), midiapp::MaximumBeatFinderHits));

        for (auto const& note : source)
        {
            if (hits.size() >= midiapp::MaximumBeatFinderHits)
            {
                break;
            }

            hits.push_back(midiapp::Onset{ old.SecondsAtTick(clipStart + note.Tick), static_cast<double>(note.Velocity) / 65535.0 });
        }

        auto const onsets = midiapp::FindOnsets(std::move(hits));

        if (onsets.size() < 4)
        {
            edit.Problem = BeatTempoProblem::TooFewNotes;
            return edit;
        }

        auto const beatTicks = BeatNoteTicks(settings.Beat);
        auto const quarters = static_cast<double>(beatTicks) / static_cast<double>(TicksPerQuarterNote);
        auto const startTempo = Clamped(std::isfinite(settings.StartBeatsPerMinute) ? settings.StartBeatsPerMinute : 120.0);
        auto const period = midiapp::EstimateBeatPeriod(onsets, 60.0 / startTempo * quarters);
        auto const beats = period > 0.0 ? midiapp::TrackBeats(onsets, period, settings.Drift) : std::vector<double>{};

        if (beats.size() < 3)
        {
            edit.Problem = BeatTempoProblem::NoBeat;
            return edit;
        }

        // The grid: beats of the chosen note value from the start of the bar the first beat is in.
        auto const firstOld = NearestTick(old, beats.front());
        auto const barTick = TickAtBar(sequence.Meter, BarPositionAtTick(sequence.Meter, firstOld).Bar);
        auto const beatBefore = barTick + std::max<int64_t>(0, (firstOld - barTick) / beatTicks) * beatTicks;
        auto const oneBeat = old.SecondsAtTick(beatBefore + beatTicks) - old.SecondsAtTick(beatBefore);
        auto const intoBeat = beats.front() - old.SecondsAtTick(beatBefore);

        // The first beat goes on the grid beat nearest it. A lead-in from the grid beat before it
        // takes up the difference, so nothing before the part moves. At the very start of the song
        // there's no room for one, and the part moves by less than half a beat instead.
        int64_t first{ 0 };
        std::optional<int64_t> leadIn{};
        double shift{ 0 };

        if (intoBeat >= 0.5 * oneBeat)
        {
            first = beatBefore + beatTicks;
            leadIn = beatBefore;
        }
        else if (beatBefore - beatTicks >= 0)
        {
            first = beatBefore;
            leadIn = beatBefore - beatTicks;
        }
        else
        {
            first = beatBefore;
            shift = old.SecondsAtTick(first) - beats.front();
        }

        auto const changesFrom = leadIn.value_or(first);
        std::vector<TempoPoint> tempo{};

        for (auto const& point : sequence.Tempo)
        {
            if (point.Tick < changesFrom)
            {
                tempo.push_back(point);
            }
        }

        if (leadIn.has_value())
        {
            // The lead-in's tempo puts the first beat at the moment it was played. A ramp before it
            // now ends at the lead-in's tempo, which moves where the lead-in starts, so it's worked
            // out a few times.
            TempoPoint lead{ *leadIn, startTempo, false };
            auto seconds = beats.front() - old.SecondsAtTick(*leadIn);

            for (int pass = 0; pass < 4 && seconds > 0.0; ++pass)
            {
                lead.BeatsPerMinute = Clamped(60.0 * quarters / seconds);

                auto prefix = tempo;
                prefix.push_back(lead);
                auto const after = beats.front() - TempoMap{ prefix }.SecondsAtTick(*leadIn);

                if (!(after > 0.0) || std::abs(after - seconds) < 1e-9)
                {
                    break;
                }

                seconds = after;
            }

            tempo.push_back(lead);
        }

        auto const found = TempoPointsForBeats(beats, first, beatTicks);
        tempo.insert(tempo.end(), found.begin(), found.end());

        auto const last = first + static_cast<int64_t>(beats.size() - 1) * beatTicks;

        // After the last beat, the tempo goes back to what it was there.
        auto const restore = [&](int64_t oldTick)
        {
            auto const at = std::upper_bound(sequence.Tempo.begin(), sequence.Tempo.end(), oldTick,
                [](int64_t value, TempoPoint const& point) { return value < point.Tick; });
            auto const index = static_cast<size_t>(std::max<ptrdiff_t>(0, std::distance(sequence.Tempo.begin(), at) - 1));

            TempoPoint point{};
            point.Tick = last;
            point.BeatsPerMinute = Clamped(old.BeatsPerMinuteAtTick(oldTick));
            point.RampToNext = index < sequence.Tempo.size() && sequence.Tempo[index].RampToNext && index + 1 < sequence.Tempo.size();

            if (tempo.empty() || std::abs(tempo.back().BeatsPerMinute - point.BeatsPerMinute) > 0.005 || point.RampToNext)
            {
                tempo.push_back(point);
            }
        };

        if (settings.KeepOthersInRealTime)
        {
            // Everything after the part keeps its time, so the tempo changes after it move with it.
            auto const lastOld = NearestTick(old, beats.back());
            restore(lastOld);

            for (auto const& point : sequence.Tempo)
            {
                if (point.Tick > lastOld)
                {
                    auto moved = point;
                    moved.Tick = std::clamp<int64_t>(point.Tick + (last - lastOld), last + 1, SequenceLimits{}.MaximumTick);

                    if (moved.Tick > tempo.back().Tick)
                    {
                        tempo.push_back(moved);
                    }
                }
            }
        }
        else
        {
            restore(last);

            for (auto const& point : sequence.Tempo)
            {
                if (point.Tick > last)
                {
                    tempo.push_back(point);
                }
            }
        }

        if (tempo.empty() || tempo.front().Tick != 0)
        {
            tempo.insert(tempo.begin(), TempoPoint{ 0, sequence.Tempo.empty() ? 120.0 : sequence.Tempo.front().BeatsPerMinute, false });
        }

        TempoMap const updated{ tempo };
        Retimer const retime{ old, updated };

        edit.Beats = beats.size();
        edit.TempoChanges = found.size() + (leadIn.has_value() ? 1 : 0);
        edit.SlowestBeatsPerMinute = found.empty() ? 0.0 : std::min_element(found.begin(), found.end(),
            [](TempoPoint const& a, TempoPoint const& b) { return a.BeatsPerMinute < b.BeatsPerMinute; })->BeatsPerMinute;
        edit.FastestBeatsPerMinute = found.empty() ? 0.0 : std::max_element(found.begin(), found.end(),
            [](TempoPoint const& a, TempoPoint const& b) { return a.BeatsPerMinute < b.BeatsPerMinute; })->BeatsPerMinute;
        edit.Tempo = std::move(tempo);

        // This clip: always keeps its time.
        auto mine = *clip;
        auto const myStart = RetimeClip(mine, clipStart, retime, shift);
        auto const myLength = PlayedLength(*clip, placement);
        edit.Clips.push_back(std::move(mine));

        auto tracks = sequence.Tracks;
        bool tracksChanged{ false };
        bool placed{ false };

        // Only clips used once, and not looping, can move their notes: anything else plays its
        // notes in more than one place in time.
        std::unordered_map<std::wstring, size_t> uses{};

        if (settings.KeepOthersInRealTime)
        {
            ForEachTrack(sequence, [&uses](Track const& track, size_t)
            {
                for (auto const& other : track.Timeline)
                {
                    ++uses[other.ClipId];
                }

                for (auto const& slot : track.Slots)
                {
                    ++uses[slot];
                }

                return true;
            });
        }

        std::function<void(std::vector<Track>&)> visit = [&](std::vector<Track>& level)
        {
            for (auto& track : level)
            {
                visit(track.Children);

                for (auto& other : track.Timeline)
                {
                    if (!placed && track.Id == trackId && other == placement)
                    {
                        placed = true;
                        auto const before = other;
                        RetimePlacement(other, myStart, retime, shift);
                        tracksChanged = tracksChanged || other != before;
                        continue;
                    }

                    if (!settings.KeepOthersInRealTime)
                    {
                        continue;
                    }

                    auto const otherClip = FindClip(sequence, other.ClipId);

                    if (otherClip != nullptr && otherClip->Kind == ClipKind::Notes && uses[other.ClipId] == 1 && !Loops(*otherClip, other) &&
                        otherClip->Id != clip->Id)
                    {
                        auto moved = *otherClip;
                        RetimePlacement(other, RetimeClip(moved, other.Tick, retime, 0.0), retime, 0.0);
                        edit.Clips.push_back(std::move(moved));
                    }
                    else
                    {
                        RetimePlacement(other, retime(other.Tick), retime, 0.0);
                    }

                    tracksChanged = true;
                }

                if (settings.KeepOthersInRealTime)
                {
                    tracksChanged = true;

                    for (auto& lane : track.Lanes)
                    {
                        for (auto& point : lane.Points)
                        {
                            point.Tick = retime(point.Tick);
                        }
                    }

                    for (auto& tag : track.Tags)
                    {
                        tag.Tick = retime(tag.Tick);
                    }
                }

                // Keep each timeline in order, in case the part's start moved past a neighbor.
                std::stable_sort(track.Timeline.begin(), track.Timeline.end(),
                    [](Placement const& a, Placement const& b) { return a.Tick < b.Tick; });
            }
        };

        visit(tracks);

        if (tracksChanged)
        {
            edit.Tracks = std::move(tracks);
        }

        // The words sung by this part follow its notes. With real time kept, all of them do.
        if (sequence.Lyrics.has_value() && LyricSyllableCount(*sequence.Lyrics) != 0)
        {
            auto lyrics = *sequence.Lyrics;

            auto const moveWords = [&](std::vector<Lyric>& syllables, bool sungHere)
            {
                for (auto& syllable : syllables)
                {
                    auto const inPart = sungHere && syllable.Tick >= clipStart && syllable.Tick < clipStart + myLength;
                    if (settings.KeepOthersInRealTime || inPart)
                    {
                        syllable.Tick = retime(syllable.Tick, inPart ? shift : 0.0);
                    }
                }
                std::stable_sort(syllables.begin(), syllables.end(), [](Lyric const& a, Lyric const& b) { return a.Tick < b.Tick; });
            };

            moveWords(lyrics.Syllables, lyrics.TrackId == trackId);
            bool changed = lyrics.Syllables != sequence.Lyrics->Syllables;

            for (size_t i = 0; i < lyrics.Streams.size(); ++i)
            {
                moveWords(lyrics.Streams[i].Syllables, LyricSingerTrackId(sequence, lyrics, i + 1) == trackId);
                changed = changed || lyrics.Streams[i].Syllables != sequence.Lyrics->Streams[i].Syllables;
            }

            if (changed)
            {
                edit.LyricsChanged = true;
                edit.Lyrics = std::move(lyrics);
            }
        }

        // Keys, chords and markers are about the song's beats, so they move only when real time is kept.
        if (settings.KeepOthersInRealTime)
        {
            if (sequence.Harmony.has_value())
            {
                auto harmony = *sequence.Harmony;

                for (auto& key : harmony.Keys)
                {
                    key.Tick = retime(key.Tick);
                }

                for (auto& chord : harmony.Chords)
                {
                    auto const start = retime(chord.Tick);
                    chord.Length = std::max<int64_t>(1, retime(chord.Tick + chord.Length) - start);
                    chord.Tick = start;
                }

                if (harmony.Keys != sequence.Harmony->Keys || harmony.Chords != sequence.Harmony->Chords)
                {
                    edit.HarmonyChanged = true;
                    edit.Harmony = std::move(harmony);
                }
            }

            auto tags = sequence.Tags;

            for (auto& tag : tags)
            {
                tag.Tick = retime(tag.Tick);
            }

            if (tags != sequence.Tags)
            {
                edit.TagsChanged = true;
                edit.Tags = std::move(tags);
            }
        }

        return edit;
    }

    _Use_decl_annotations_
    std::unique_ptr<SequenceChange> MakeWholeClipChange(Clip before, Clip after)
    {
        auto const cost = (before.Notes.size() + after.Notes.size()) * sizeof(Note) +
            (before.Events.size() + after.Events.size()) * sizeof(ClipEvent) + 2 * sizeof(Clip);
        auto const id = before.Id;

        return std::make_unique<SnapshotChange<Clip>>(
            [id](Sequence& sequence) { return FindClip(sequence, id); }, std::move(before), std::move(after), cost);
    }
}
